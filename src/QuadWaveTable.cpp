#include "plugin.hpp"
#include <osdialog.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Quad Wave Table (Warrior Audio Labs): four-oscillator wavetable
// synthesizer, ported from the Virack/Music Software Modular Quad
// Wavetable Oscillator design (see QuadWaveTable_Design_Spec.md).
// Original C++ implementation of the documented behaviour; wavetable
// files ship only in the owner-designated set under res/wavetables/.
// Param/input/output enum order = panel creation (tab) order.

static float utSan(float v) { return std::isfinite(v) ? v : 0.f; }
static int utClampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float utClampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float utClamp01(float v) { return utClampf(utSan(v), 0.f, 1.f); }
static float parseFirstFloat(const std::string& s, bool* ok) {
	const char* c = s.c_str();
	while (*c && !((*c >= '0' && *c <= '9') || *c == '-' || *c == '+')) c++;
	if (!*c) { if (ok) *ok = false; return 0.f; }
	char* end = nullptr;
	float v = std::strtof(c, &end);
	if (ok) *ok = end != c && std::isfinite(v);
	return v;
}

// ---- Wavetable data + Serum-style WAV loader (behaviour port of WavetableLoader) ----
struct WavetableData {
	std::string name;
	int frameSize = 2048;
	std::vector<std::vector<float>> frames;
	bool empty() const { return frames.empty(); }
};

static bool loadWavetableFile(const std::string& path, WavetableData& out) {
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f) return false;
	std::vector<uint8_t> bytes;
	uint8_t buf[8192];
	size_t n;
	while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
		bytes.insert(bytes.end(), buf, buf + n);
	std::fclose(f);
	if (bytes.size() < 44) return false;
	auto u16 = [&](size_t o) -> int { return (int) bytes[o] | ((int) bytes[o + 1] << 8); };
	auto u32 = [&](size_t o) -> uint32_t { return (uint32_t) bytes[o] | ((uint32_t) bytes[o + 1] << 8) | ((uint32_t) bytes[o + 2] << 16) | ((uint32_t) bytes[o + 3] << 24); };
	if (std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) return false;
	int channels = 1;
	int bitsPerSample = 16;
	int audioFormat = 1;
	long dataOffset = -1;
	long dataSize = 0;
	int clmFrameSize = 2048;
	size_t offset = 12;
	while (offset + 8 <= bytes.size()) {
		std::string id((const char*) &bytes[offset], 4);
		uint32_t size = u32(offset + 4);
		size_t chunkStart = offset + 8;
		if (id == "fmt " && size >= 16 && chunkStart + 16 <= bytes.size()) {
			audioFormat = u16(chunkStart);
			channels = std::max(1, u16(chunkStart + 2));
			bitsPerSample = u16(chunkStart + 14);
		} else if (id == "data") {
			dataOffset = (long) chunkStart;
			dataSize = (long) size;
		} else if (id == "clm ") {
			std::string payload((const char*) &bytes[chunkStart], std::min<size_t>(size, bytes.size() - chunkStart));
			size_t lt = payload.find("<!>");
			if (lt != std::string::npos) {
				int v = std::atoi(payload.c_str() + lt + 3);
				if (v > 0) clmFrameSize = v;
			}
		}
		offset = chunkStart + size + (size % 2);
	}
	if (dataOffset < 0) return false;
	int sampleBytes = std::max(1, bitsPerSample / 8);
	long available = std::min(dataSize, (long) bytes.size() - dataOffset);
	long totalSamples = available / sampleBytes / std::max(1, channels);
	if (totalSamples <= 0) return false;
	std::vector<float> samples((size_t) totalSamples, 0.f);
	for (long i = 0; i < totalSamples; i++) {
		size_t sOff = (size_t) dataOffset + (size_t) i * (size_t) channels * (size_t) sampleBytes;
		float v = 0.f;
		if (audioFormat == 3 && bitsPerSample == 32) {
			uint32_t bits = u32(sOff);
			std::memcpy(&v, &bits, 4);
		} else if (bitsPerSample == 16) {
			int16_t s = (int16_t) ((uint16_t) bytes[sOff] | ((uint16_t) bytes[sOff + 1] << 8));
			v = (float) s / 32768.f;
		} else if (bitsPerSample == 24) {
			int32_t val = (int32_t) bytes[sOff] | ((int32_t) bytes[sOff + 1] << 8) | ((int32_t) bytes[sOff + 2] << 16);
			if (val & 0x800000) val |= ~0xFFFFFF;
			v = (float) val / 8388608.f;
		} else if (bitsPerSample == 32) {
			int32_t s = (int32_t) u32(sOff);
			v = (float) s / 2147483648.f;
		}
		if (!std::isfinite(v)) v = 0.f;
		samples[(size_t) i] = utClampf(v, -1.f, 1.f);
	}
	int frameSize = std::max(1, clmFrameSize);
	long frameCount = totalSamples / frameSize;
	if (totalSamples % frameSize != 0) frameCount += 1;
	if (frameCount <= 0) frameCount = 1;
	out.frameSize = frameSize;
	out.frames.clear();
	out.frames.reserve((size_t) frameCount);
	for (long fr = 0; fr < frameCount; fr++) {
		std::vector<float> frame((size_t) frameSize, 0.f);
		long base = fr * frameSize;
		for (int i = 0; i < frameSize; i++) {
			long idx = base + i;
			if (idx < (long) samples.size()) frame[(size_t) i] = samples[(size_t) idx];
			else if (!samples.empty()) frame[(size_t) i] = samples.back();
		}
		out.frames.push_back(std::move(frame));
	}
	return !out.frames.empty();
}

static float sampleWavetable(const WavetableData* table, double phase, float position) {
	if (!table || table->frames.empty()) {
		double p = phase - std::floor(phase);
		return (float) std::sin(p * 2.0 * 3.14159265358979);
	}
	int frameCount = (int) table->frames.size();
	float fp = utClampf(position * (float) std::max(0, frameCount - 1), 0.f, (float) (frameCount - 1));
	int f0 = (int) std::floor(fp);
	int f1 = std::min(frameCount - 1, f0 + 1);
	float ff = fp - (float) f0;
	const std::vector<float>& frameA = table->frames[(size_t) f0];
	const std::vector<float>& frameB = table->frames[(size_t) f1];
	int size = table->frameSize;
	double p = (phase - std::floor(phase)) * (double) size;
	int i0 = ((int) std::floor(p)) % size;
	if (i0 < 0) i0 += size;
	int i1 = (i0 + 1) % size;
	float sf = (float) (p - std::floor(p));
	float a = frameA[(size_t) i0] * (1.f - sf) + frameA[(size_t) i1] * sf;
	float b = frameB[(size_t) i0] * (1.f - sf) + frameB[(size_t) i1] * sf;
	return a * (1.f - ff) + b * ff;
}

struct QuadWaveTable : Module {
	enum ParamId {
		OSC_SELECTOR_PARAM,
		OSC_ENABLE_PARAM, OSC_FREE_RUNNING_PARAM,
		OSC_WAVETABLE_PARAM, OSC_POSITION_PARAM, OSC_MORPH_PARAM, OSC_MORPH_TARGET_PARAM,
		OSC_OCTAVE_PARAM, OSC_FINE_PARAM, OSC_VOICES_PARAM, OSC_UNISON_PARAM, OSC_DETUNE_PARAM, OSC_SPREAD_PARAM,
		OSC_CHORD_MODE_PARAM, OSC_CHORD_TYPE_PARAM, OSC_SUB_LEVEL_PARAM, OSC_SUB_OCTAVE_PARAM, OSC_FM_AMOUNT_PARAM, OSC_FM_SOURCE_PARAM,
		OSC_RING_AMOUNT_PARAM, OSC_RING_SOURCE_PARAM, OSC_ATTACK_PARAM, OSC_RELEASE_PARAM, OSC_LEVEL_PARAM,
		MASTER_VOLUME_PARAM, MASTER_TUNE_PARAM, MASTER_DETUNE_PARAM, WARMTH_PARAM, CAPTURE_A_PARAM, CAPTURE_B_PARAM,
		PRESET_MORPH_PARAM, MORPH_CURVE_PARAM, MORPH_STEPS_PARAM,
		PARAMS_LEN
	};
	enum InputId {
		IN_POLY_PITCH, IN_POLY_GATE, IN_MASTER_VOCT, IN_MASTER_GATE, IN_MORPH_CV,
		ENUMS(IN_VOCT, 4), ENUMS(IN_GATE, 4), ENUMS(IN_FM, 4), ENUMS(IN_POSITION, 4), ENUMS(IN_MORPHCV, 4), ENUMS(IN_LEVELCV, 4),
		INPUTS_LEN
	};
	enum OutputId {
		OUT_MIX_R,
		OUT_MIX, OUT_MIX_L,
		ENUMS(OUT_OSC, 4),
		OUTPUTS_LEN
	};
	enum LightId { LIGHTS_LEN };

	struct OscSettings {
		bool enable = true;
		int wavetable = 0;
		float position = 0.f;
		float morph = 0.f;
		int morphTarget = 0;
		int octave = 0;
		float fine = 0.f;
		int voices = 1;
		bool unison = false;
		float detune = 10.f;
		float spread = 0.5f;
		bool chordMode = false;
		int chordType = 0;
		float subLevel = 0.f;
		int subOctave = -1;
		float fmAmount = 0.f;
		int fmSource = 0;
		float ringAmount = 0.f;
		int ringSource = 0;
		float attackFrac = 0.241f;  // ~0.01 s on 0.001-5 log (original default 0.01 s)
		float releaseFrac = 0.302f; // ~0.2 s on 0.001-10 log (original default 0.2 s)
		float level = 0.8f;
		bool freeRunning = true;
	};
	std::array<OscSettings, 4> osc{};
	int lastOsc = 0;
	int routingMode = 0; // 0 Distribute, 1 Broadcast, 2 Blocks

	struct Snapshot {
		bool has = false;
		std::array<OscSettings, 4> oscs{};
		float masterVol = 0.8f, masterTune = 0.f, masterDetune = 0.f, warmth = 0.f;
	};
	Snapshot snapA, snapB;

	// ---- wavetable store ----
	struct TableRef {
		std::string category;
		std::string name;
		std::string path;
		bool isUser = false;
	};
	std::vector<TableRef> tableRefs;
	std::map<int, std::shared_ptr<WavetableData>> tableCache;
	std::vector<int> cacheOrder;
	std::mutex storeMutex;
	bool storeLoaded = false;

	void scanWavDir(const std::string& dir, const std::string& rel, std::vector<TableRef>& refs) {
		DIR* d = opendir(dir.c_str());
		if (!d) return;
		std::vector<std::string> names;
		while (auto* e = readdir(d)) {
			std::string name = e->d_name;
			if (name == "." || name == "..") continue;
			names.push_back(name);
		}
		closedir(d);
		std::sort(names.begin(), names.end());
		for (auto& name : names) {
			std::string full = dir + "/" + name;
			std::string relChild = rel.empty() ? name : rel + "/" + name;
			struct stat st;
			if (stat(full.c_str(), &st) != 0) continue;
			if (S_ISDIR(st.st_mode)) {
				scanWavDir(full, relChild, refs);
			} else if (S_ISREG(st.st_mode)) {
				std::string low = name;
				for (char& c : low) if (c >= 'A' && c <= 'Z') c = (char) (c + 32);
				if (low.size() < 4 || low.compare(low.size() - 4, 4, ".wav") != 0) continue;
				TableRef ref;
				std::string parent = rel;
				if (parent.empty()) {
					ref.category = "Built-in";
				} else {
					std::string cat;
					size_t pos = 0;
					while (pos <= parent.size()) {
						size_t slash = parent.find('/', pos);
						std::string part = parent.substr(pos, slash == std::string::npos ? std::string::npos : slash - pos);
						if (!part.empty()) { if (!cat.empty()) cat += " / "; cat += part; }
						if (slash == std::string::npos) break;
						pos = slash + 1;
					}
					ref.category = cat.empty() ? "Built-in" : cat;
				}
				ref.name = name.substr(0, name.size() - 4);
				ref.path = full;
				ref.isUser = false;
				refs.push_back(ref);
			}
		}
	}
	void ensureStoreLoaded() {
		std::lock_guard<std::mutex> lock(storeMutex);
		if (storeLoaded) return;
		storeLoaded = true;
		std::string base = asset::plugin(pluginInstance, "res/wavetables");
		if (base.empty()) return;
		std::vector<TableRef> refs;
		scanWavDir(base, "", refs);
		std::sort(refs.begin(), refs.end(), [](const TableRef& a, const TableRef& b) {
			if (a.category != b.category) return a.category < b.category;
			return a.name < b.name;
		});
		tableRefs = std::move(refs);
	}
	std::shared_ptr<WavetableData> tableAt(int idx) {
		ensureStoreLoaded();
		std::lock_guard<std::mutex> lock(storeMutex);
		if (tableRefs.empty()) return nullptr;
		idx = utClampi(idx, 0, (int) tableRefs.size() - 1);
		auto it = tableCache.find(idx);
		if (it != tableCache.end()) {
			return it->second; // hit path: no allocation, no reordering (eviction is insertion-order)
		}
		auto tbl = std::make_shared<WavetableData>();
		tbl->name = tableRefs[(size_t) idx].name;
		if (!loadWavetableFile(tableRefs[(size_t) idx].path, *tbl)) {
			return nullptr;
		}
		tableCache[idx] = tbl;
		cacheOrder.push_back(idx);
		while ((int) cacheOrder.size() > 64) {
			int old = cacheOrder.front();
			cacheOrder.erase(cacheOrder.begin());
			tableCache.erase(old);
			// Keep tables currently in use by the DSP from being dropped mid-note:
			// the shared_ptr in the local variables of the current block keeps them alive.
		}
		return tbl;
	}
	int tableCount() {
		ensureStoreLoaded();
		std::lock_guard<std::mutex> lock(storeMutex);
		return (int) tableRefs.size();
	}
	std::string tableDisplayName(int idx) {
		ensureStoreLoaded();
		std::lock_guard<std::mutex> lock(storeMutex);
		if (tableRefs.empty()) return "No wavetables";
		idx = utClampi(idx, 0, (int) tableRefs.size() - 1);
		return tableRefs[(size_t) idx].category + " — " + tableRefs[(size_t) idx].name;
	}
	// Resolve a stored (category, name) pair back to a table index in the
	// current scan. Returns -1 when not found (caller keeps stored index).
	int resolveTableIndex(const std::string& category, const std::string& name) {
		ensureStoreLoaded();
		std::lock_guard<std::mutex> lock(storeMutex);
		for (size_t i = 0; i < tableRefs.size(); i++) {
			if (tableRefs[i].category == category && tableRefs[i].name == name)
				return (int) i;
		}
		return -1;
	}
	// Current (category, name) for an index; empty strings when out of range.
	void tableKey(int idx, std::string& category, std::string& name) {
		category.clear(); name.clear();
		ensureStoreLoaded();
		std::lock_guard<std::mutex> lock(storeMutex);
		if (idx < 0 || idx >= (int) tableRefs.size()) return;
		category = tableRefs[(size_t) idx].category;
		name = tableRefs[(size_t) idx].name;
	}

	int addUserTable(const std::string& path) {
		ensureStoreLoaded();
		auto tbl = std::make_shared<WavetableData>();
		if (!loadWavetableFile(path, *tbl)) return -1;
		std::lock_guard<std::mutex> lock(storeMutex);
		TableRef ref;
		ref.category = "User";
		{
			std::string base = path.substr(path.find_last_of('/') + 1);
			size_t dot = base.find_last_of('.');
			ref.name = dot == std::string::npos ? base : base.substr(0, dot);
		}
		ref.path = path;
		ref.isUser = true;
		tableRefs.push_back(ref);
		int idx = (int) tableRefs.size() - 1;
		tableCache[idx] = tbl;
		cacheOrder.push_back(idx);
		return idx;
	}

	// ---- quantities ----
	struct OscSelectorQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return string::f("Oscillator %d", utClampi((int) std::round(getValue()), 1, 4));
		}
		void setDisplayValueString(std::string s) override {
			bool ok = false;
			float v = parseFirstFloat(s, &ok);
			if (ok) setValue((float) utClampi((int) std::round(v), 1, 4));
		}
	};
	struct WavetableQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<QuadWaveTable*>(module);
			if (!m) return "No wavetables";
			return m->tableDisplayName((int) std::round(getValue()));
		}
		void setDisplayValueString(std::string s) override {
			auto* m = dynamic_cast<QuadWaveTable*>(module);
			if (!m) return;
			m->ensureStoreLoaded();
			std::lock_guard<std::mutex> lock(m->storeMutex);
			for (size_t i = 0; i < m->tableRefs.size(); i++) {
				std::string full = m->tableRefs[i].category + " — " + m->tableRefs[i].name;
				if (s == full || s == m->tableRefs[i].name) { setValue((float) i); return; }
			}
			bool ok = false;
			float v = parseFirstFloat(s, &ok);
			if (ok) setValue((float) utClampi((int) std::round(v) - 1, 0, std::max(0, (int) m->tableRefs.size() - 1)));
		}
	};
	struct LogSecQuantity : ParamQuantity {
		float minS = 0.001f;
		float maxS = 5.f;
		float fracToSec(float f) const { return minS * std::pow(maxS / minS, utClamp01(f)); }
		float secToFrac(float s) const {
			s = utClampf(s, minS, maxS);
			return utClamp01(std::log(s / minS) / std::log(maxS / minS));
		}
		std::string getDisplayValueString() override {
			float sec = fracToSec(getValue());
			if (sec < 1.f) return string::f("%.0f ms", (double) std::round(sec * 1000.f));
			return string::f("%.2f s", (double) sec);
		}
		float getDisplayValue() override { return fracToSec(getValue()); }
		void setDisplayValue(float sec) override { setValue(secToFrac(sec)); }
		void setDisplayValueString(std::string s) override {
			bool ok = false;
			float v = parseFirstFloat(s, &ok);
			if (!ok) return;
			// Typed values are read as milliseconds when the string says ms, else seconds.
			if (s.find("ms") != std::string::npos) v /= 1000.f;
			setValue(secToFrac(v));
		}
	};
	struct CentsQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return string::f("%+d cents", (int) std::round(getValue()));
		}
	};
	struct MasterTuneQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return string::f("%+d semitones", (int) std::round(getValue()));
		}
		void setDisplayValueString(std::string s) override {
			bool ok = false;
			float v = parseFirstFloat(s, &ok);
			if (ok) setValue(utClampf(v, -24.f, 24.f));
		}
	};

	QuadWaveTable() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configParam<OscSelectorQuantity>(OSC_SELECTOR_PARAM, 1.f, 4.f, 1.f, "Oscillator");
		getParamQuantity(OSC_SELECTOR_PARAM)->snapEnabled = true;
		configSwitch(OSC_ENABLE_PARAM, 0.f, 1.f, 1.f, "Oscillator Enable", {"Off", "On"});
		configSwitch(OSC_FREE_RUNNING_PARAM, 0.f, 1.f, 1.f, "Free Running", {"Off", "On"});
		configParam<WavetableQuantity>(OSC_WAVETABLE_PARAM, 0.f, 4096.f, 0.f, "Wavetable");
		getParamQuantity(OSC_WAVETABLE_PARAM)->snapEnabled = true;
		configParam(OSC_POSITION_PARAM, 0.f, 1.f, 0.f, "Oscillator Position", " %", 0.f, 100.f);
		configParam(OSC_MORPH_PARAM, 0.f, 1.f, 0.f, "Oscillator Morph", " %", 0.f, 100.f);
		configParam<WavetableQuantity>(OSC_MORPH_TARGET_PARAM, 0.f, 4096.f, 0.f, "Morph Target Wavetable");
		getParamQuantity(OSC_MORPH_TARGET_PARAM)->snapEnabled = true;
		configParam(OSC_OCTAVE_PARAM, -4.f, 4.f, 0.f, "Oscillator Octave", " semitones");
		getParamQuantity(OSC_OCTAVE_PARAM)->snapEnabled = true;
		configParam<CentsQuantity>(OSC_FINE_PARAM, -100.f, 100.f, 0.f, "Oscillator Fine", " cents");
		configParam(OSC_VOICES_PARAM, 1.f, 8.f, 1.f, "Oscillator Voices");
		getParamQuantity(OSC_VOICES_PARAM)->snapEnabled = true;
		configSwitch(OSC_UNISON_PARAM, 0.f, 1.f, 0.f, "Unison", {"Off", "On"});
		configParam<CentsQuantity>(OSC_DETUNE_PARAM, 0.f, 100.f, 10.f, "Unison Detune", " cents");
		configParam(OSC_SPREAD_PARAM, 0.f, 1.f, 0.5f, "Unison Spread", " %", 0.f, 100.f);
		configSwitch(OSC_CHORD_MODE_PARAM, 0.f, 1.f, 0.f, "Chord Mode", {"Off", "On"});
		configSwitch(OSC_CHORD_TYPE_PARAM, 0.f, 11.f, 0.f, "Chord Type",
			{"Off", "Maj", "Min", "Sus2", "Sus4", "Dim", "Aug", "7th", "Min7", "Maj7", "5th", "Oct"});
		configParam(OSC_SUB_LEVEL_PARAM, 0.f, 1.f, 0.f, "Sub Oscillator Level", " %", 0.f, 100.f);
		configParam(OSC_SUB_OCTAVE_PARAM, -2.f, 0.f, -1.f, "Sub Oscillator Octave", " octaves");
		getParamQuantity(OSC_SUB_OCTAVE_PARAM)->snapEnabled = true;
		configParam(OSC_FM_AMOUNT_PARAM, 0.f, 1.f, 0.f, "FM Amount", " %", 0.f, 100.f);
		configSwitch(OSC_FM_SOURCE_PARAM, 0.f, 4.f, 0.f, "FM Source", {"Off", "Osc 1", "Osc 2", "Osc 3", "Osc 4"});
		configParam(OSC_RING_AMOUNT_PARAM, 0.f, 1.f, 0.f, "Ring Mod Amount", " %", 0.f, 100.f);
		configSwitch(OSC_RING_SOURCE_PARAM, 0.f, 4.f, 0.f, "Ring Mod Source", {"Off", "Osc 1", "Osc 2", "Osc 3", "Osc 4"});
		configParam<LogSecQuantity>(OSC_ATTACK_PARAM, 0.f, 1.f, 0.241f, "Oscillator Attack", " s");
		configParam<LogSecQuantity>(OSC_RELEASE_PARAM, 0.f, 1.f, 0.302f, "Oscillator Release", " s");
		configParam(OSC_LEVEL_PARAM, 0.f, 1.f, 0.8f, "Oscillator Level", " %", 0.f, 100.f);
		configParam(MASTER_VOLUME_PARAM, 0.f, 1.f, 0.8f, "Master Volume", " %", 0.f, 100.f);
		configParam<MasterTuneQuantity>(MASTER_TUNE_PARAM, -24.f, 24.f, 0.f, "Master Tune");
		getParamQuantity(MASTER_TUNE_PARAM)->snapEnabled = true;
		configParam<CentsQuantity>(MASTER_DETUNE_PARAM, 0.f, 100.f, 0.f, "Master Detune", " cents");
		configParam(WARMTH_PARAM, 0.f, 100.f, 0.f, "Output Warmth", " %");
		configButton(CAPTURE_A_PARAM, "Capture Snapshot A");
		configButton(CAPTURE_B_PARAM, "Capture Snapshot B");
		configParam(PRESET_MORPH_PARAM, 0.f, 1.f, 0.f, "Preset Morph", " %", 0.f, 100.f);
		configSwitch(MORPH_CURVE_PARAM, 0.f, 4.f, 0.f, "Preset Morph Curve", {"Linear", "Ease In", "Ease Out", "S-Curve", "Stepped"});
		configParam(MORPH_STEPS_PARAM, 2.f, 16.f, 8.f, "Preset Morph Steps");
		getParamQuantity(MORPH_STEPS_PARAM)->snapEnabled = true;
		auto setLogRange = [this](int pid, float lo, float hi) {
			if (auto* q = dynamic_cast<LogSecQuantity*>(getParamQuantity(pid))) {
				q->minS = lo;
				q->maxS = hi;
			}
		};
		setLogRange(OSC_ATTACK_PARAM, 0.001f, 5.f);
		setLogRange(OSC_RELEASE_PARAM, 0.001f, 10.f);

		configInput(IN_POLY_PITCH, "Poly Pitch Input");
		configInput(IN_POLY_GATE, "Poly Gate Input");
		configInput(IN_MASTER_VOCT, "Master V/Oct Input");
		configInput(IN_MASTER_GATE, "Master Gate Input");
		configInput(IN_MORPH_CV, "Preset Morph CV Input");
		for (int i = 0; i < 4; i++) {
			configInput(IN_VOCT + i, string::f("Osc %d V/Oct Input", i + 1));
			configInput(IN_GATE + i, string::f("Osc %d Gate Input", i + 1));
			configInput(IN_FM + i, string::f("Osc %d FM Input", i + 1));
			configInput(IN_POSITION + i, string::f("Osc %d Position CV Input", i + 1));
			configInput(IN_MORPHCV + i, string::f("Osc %d Morph CV Input", i + 1));
			configInput(IN_LEVELCV + i, string::f("Osc %d Level CV Input", i + 1));
		}
		configOutput(OUT_MIX_R, "Mix Output Right");
		configOutput(OUT_MIX, "Mix Output");
		configOutput(OUT_MIX_L, "Mix Output Left");
		for (int i = 0; i < 4; i++)
			configOutput(OUT_OSC + i, string::f("Osc %d Output", i + 1));

		auto wavetableQty = dynamic_cast<WavetableQuantity*>(getParamQuantity(OSC_WAVETABLE_PARAM));
		(void) wavetableQty;
		ensureStoreLoaded();
		syncEditorFromOsc(0);
	}

	float paramVal(int pid) { return utSan(params[pid].getValue()); }
	int paramInt(int pid, int lo, int hi) { return utClampi((int) std::round(paramVal(pid)), lo, hi); }
	bool connected(int iid) { return inputs[iid].isConnected(); }
	float inputVolts(int iid, int ch) {
		if (!connected(iid)) return 0.f;
		int n = std::max(1, inputs[iid].getChannels());
		return utSan(inputs[iid].getVoltage(std::min(ch, n - 1)));
	}
	int polyChannels(int iid) { return connected(iid) ? std::max(0, inputs[iid].getChannels()) : 0; }

	int selectedOsc() { return utClampi(paramInt(OSC_SELECTOR_PARAM, 1, 4) - 1, 0, 3); }
	void writeEditorToOsc(int idx) {
		OscSettings& s = osc[(size_t) utClampi(idx, 0, 3)];
		s.enable = paramVal(OSC_ENABLE_PARAM) > 0.5f;
		s.freeRunning = paramVal(OSC_FREE_RUNNING_PARAM) > 0.5f;
		s.wavetable = paramInt(OSC_WAVETABLE_PARAM, 0, 4096);
		s.position = utClamp01(paramVal(OSC_POSITION_PARAM));
		s.morph = utClamp01(paramVal(OSC_MORPH_PARAM));
		s.morphTarget = paramInt(OSC_MORPH_TARGET_PARAM, 0, 4096);
		s.octave = paramInt(OSC_OCTAVE_PARAM, -4, 4);
		s.fine = utClampf(paramVal(OSC_FINE_PARAM), -100.f, 100.f);
		s.voices = paramInt(OSC_VOICES_PARAM, 1, 8);
		s.unison = paramVal(OSC_UNISON_PARAM) > 0.5f;
		s.detune = utClampf(paramVal(OSC_DETUNE_PARAM), 0.f, 100.f);
		s.spread = utClamp01(paramVal(OSC_SPREAD_PARAM));
		s.chordMode = paramVal(OSC_CHORD_MODE_PARAM) > 0.5f;
		s.chordType = paramInt(OSC_CHORD_TYPE_PARAM, 0, 11);
		s.subLevel = utClamp01(paramVal(OSC_SUB_LEVEL_PARAM));
		s.subOctave = paramInt(OSC_SUB_OCTAVE_PARAM, -2, 0);
		s.fmAmount = utClamp01(paramVal(OSC_FM_AMOUNT_PARAM));
		s.fmSource = paramInt(OSC_FM_SOURCE_PARAM, 0, 4);
		s.ringAmount = utClamp01(paramVal(OSC_RING_AMOUNT_PARAM));
		s.ringSource = paramInt(OSC_RING_SOURCE_PARAM, 0, 4);
		s.attackFrac = utClamp01(paramVal(OSC_ATTACK_PARAM));
		s.releaseFrac = utClamp01(paramVal(OSC_RELEASE_PARAM));
		s.level = utClamp01(paramVal(OSC_LEVEL_PARAM));
	}
	void syncEditorFromOsc(int idx) {
		const OscSettings& s = osc[(size_t) utClampi(idx, 0, 3)];
		params[OSC_ENABLE_PARAM].setValue(s.enable ? 1.f : 0.f);
		params[OSC_FREE_RUNNING_PARAM].setValue(s.freeRunning ? 1.f : 0.f);
		params[OSC_WAVETABLE_PARAM].setValue((float) s.wavetable);
		params[OSC_POSITION_PARAM].setValue(s.position);
		params[OSC_MORPH_PARAM].setValue(s.morph);
		params[OSC_MORPH_TARGET_PARAM].setValue((float) s.morphTarget);
		params[OSC_OCTAVE_PARAM].setValue((float) s.octave);
		params[OSC_FINE_PARAM].setValue(s.fine);
		params[OSC_VOICES_PARAM].setValue((float) s.voices);
		params[OSC_UNISON_PARAM].setValue(s.unison ? 1.f : 0.f);
		params[OSC_DETUNE_PARAM].setValue(s.detune);
		params[OSC_SPREAD_PARAM].setValue(s.spread);
		params[OSC_CHORD_MODE_PARAM].setValue(s.chordMode ? 1.f : 0.f);
		params[OSC_CHORD_TYPE_PARAM].setValue((float) s.chordType);
		params[OSC_SUB_LEVEL_PARAM].setValue(s.subLevel);
		params[OSC_SUB_OCTAVE_PARAM].setValue((float) s.subOctave);
		params[OSC_FM_AMOUNT_PARAM].setValue(s.fmAmount);
		params[OSC_FM_SOURCE_PARAM].setValue((float) s.fmSource);
		params[OSC_RING_AMOUNT_PARAM].setValue(s.ringAmount);
		params[OSC_RING_SOURCE_PARAM].setValue((float) s.ringSource);
		params[OSC_ATTACK_PARAM].setValue(s.attackFrac);
		params[OSC_RELEASE_PARAM].setValue(s.releaseFrac);
		params[OSC_LEVEL_PARAM].setValue(s.level);
		lastOsc = idx;
	}
	void syncOscEditor() {
		int sel = selectedOsc();
		if (sel != lastOsc) {
			writeEditorToOsc(lastOsc);
			syncEditorFromOsc(sel);
		} else {
			writeEditorToOsc(sel);
		}
	}

	float logSecOf(int pid, float lo, float hi) {
		float f = utClamp01(paramVal(pid));
		return lo * std::pow(hi / lo, f);
	}
	float shapedMorph(float t) {
		int curve = paramInt(MORPH_CURVE_PARAM, 0, 4);
		int steps = paramInt(MORPH_STEPS_PARAM, 2, 16);
		switch (curve) {
			case 1: return t * t;
			case 2: return 1.f - (1.f - t) * (1.f - t);
			case 3: return t * t * (3.f - 2.f * t);
			case 4: {
				if (t >= 1.f) return 1.f;
				return std::floor(t * (float) steps) / (float) steps;
			}
			default: return t;
		}
	}
	void captureSnapshot(Snapshot& snap) {
		writeEditorToOsc(selectedOsc());
		snap.oscs = osc;
		snap.masterVol = paramVal(MASTER_VOLUME_PARAM);
		snap.masterTune = paramVal(MASTER_TUNE_PARAM);
		snap.masterDetune = paramVal(MASTER_DETUNE_PARAM);
		snap.warmth = paramVal(WARMTH_PARAM);
		snap.has = true;
	}
	static float lerpF(float a, float b, float t) { return a + (b - a) * t; }
	static int lerpRounded(int a, int b, float t) { return utClampi((int) std::round(a + (float) (b - a) * t), std::min(a, b), std::max(a, b)); }
	void applyPresetMorph() {
		if (!snapA.has || !snapB.has) return;
		float t = utClamp01(paramVal(PRESET_MORPH_PARAM) + (connected(IN_MORPH_CV) ? utClampf(inputs[IN_MORPH_CV].getVoltage(), 0.f, 10.f) / 10.f : 0.f));
		t = shapedMorph(t);
		for (int c = 0; c < 4; c++) {
			const OscSettings& a = snapA.oscs[(size_t) c];
			const OscSettings& b = snapB.oscs[(size_t) c];
			OscSettings& s = osc[(size_t) c];
			s.enable = lerpRounded(a.enable ? 1 : 0, b.enable ? 1 : 0, t) > 0;
			s.freeRunning = lerpRounded(a.freeRunning ? 1 : 0, b.freeRunning ? 1 : 0, t) > 0;
			s.wavetable = lerpRounded(a.wavetable, b.wavetable, t);
			s.position = lerpF(a.position, b.position, t);
			s.morph = lerpF(a.morph, b.morph, t);
			s.morphTarget = lerpRounded(a.morphTarget, b.morphTarget, t);
			s.octave = lerpRounded(a.octave, b.octave, t);
			s.fine = lerpF(a.fine, b.fine, t);
			s.voices = lerpRounded(a.voices, b.voices, t);
			s.unison = lerpRounded(a.unison ? 1 : 0, b.unison ? 1 : 0, t) > 0;
			s.detune = lerpF(a.detune, b.detune, t);
			s.spread = lerpF(a.spread, b.spread, t);
			s.chordMode = lerpRounded(a.chordMode ? 1 : 0, b.chordMode ? 1 : 0, t) > 0;
			s.chordType = lerpRounded(a.chordType, b.chordType, t);
			s.subLevel = lerpF(a.subLevel, b.subLevel, t);
			s.subOctave = lerpRounded(a.subOctave, b.subOctave, t);
			s.fmAmount = lerpF(a.fmAmount, b.fmAmount, t);
			s.fmSource = lerpRounded(a.fmSource, b.fmSource, t);
			s.ringAmount = lerpF(a.ringAmount, b.ringAmount, t);
			s.ringSource = lerpRounded(a.ringSource, b.ringSource, t);
			s.attackFrac = lerpF(a.attackFrac, b.attackFrac, t);
			s.releaseFrac = lerpF(a.releaseFrac, b.releaseFrac, t);
			s.level = lerpF(a.level, b.level, t);
		}
		params[MASTER_VOLUME_PARAM].setValue(lerpF(snapA.masterVol, snapB.masterVol, t));
		params[MASTER_TUNE_PARAM].setValue(lerpF(snapA.masterTune, snapB.masterTune, t));
		params[MASTER_DETUNE_PARAM].setValue(lerpF(snapA.masterDetune, snapB.masterDetune, t));
		params[WARMTH_PARAM].setValue(lerpF(snapA.warmth, snapB.warmth, t));
		// Refresh the focused editor from (possibly morphed) settings.
		syncEditorFromOsc(selectedOsc());
	}

	// ---- DSP state ----
	struct Voice {
		double phase = 0.0;
		double subPhase = 0.0;
		bool active = false;
		bool gate = false;
		float note = 60.f;
		float vel = 1.f;
		uint64_t age = 0;
		float envLevel = 0.f;
		int envStage = 0; // 0 idle, 1 attack, 2 sustain, 3 release
	};
	struct ChanState {
		std::array<Voice, 16> voices{};
		uint64_t nextAge = 0;
		bool lastPolyGate[16] = {};
		double warmthLP[16] = {};
		int lastAllocated = -1;
	};
	std::array<ChanState, 4> chanState{};
	double warmthLPLeft = 0.0, warmthLPRight = 0.0;
	float lastOscOut[4][16] = {};
	int prevOscChannels[4] = {1, 1, 1, 1};
	dsp::SchmittTrigger captureATrig, captureBTrig;
	static constexpr int kChordIntervals[12][4] = {
		{0, 0, 0, 0}, {0, 4, 7, 0}, {0, 3, 7, 0}, {0, 2, 7, 0}, {0, 5, 7, 0},
		{0, 3, 6, 0}, {0, 4, 8, 0}, {0, 4, 7, 10}, {0, 3, 7, 10}, {0, 4, 7, 11},
		{0, 7, 0, 0}, {0, 12, 0, 0}};
	static constexpr int kChordSizes[12] = {1, 3, 3, 3, 3, 3, 3, 4, 4, 4, 2, 2};

	void process(const ProcessArgs& args) override {
		syncOscEditor();
		if (captureATrig.process(paramVal(CAPTURE_A_PARAM) >= 0.5f)) captureSnapshot(snapA);
		if (captureBTrig.process(paramVal(CAPTURE_B_PARAM) >= 0.5f)) captureSnapshot(snapB);
		applyPresetMorph();

		float sr = args.sampleRate;
		float masterTune = paramVal(MASTER_TUNE_PARAM);
		float masterDetune = paramVal(MASTER_DETUNE_PARAM);
		float warmth = utClampf(paramVal(WARMTH_PARAM) / 100.f, 0.f, 1.f);
		bool warmthActive = warmth > 0.0001f;
		float warmthDrive = 1.f + warmth * 2.f;
		float warmthNorm = std::tanh(warmthDrive);
		float warmthCutoff = std::max(0.05f, 1.f - warmth * 0.45f);
		float masterVol = utClamp01(paramVal(MASTER_VOLUME_PARAM));

		int polyPitchCh = polyChannels(IN_POLY_PITCH);
		int polyGateCh = polyChannels(IN_POLY_GATE);
		int masterVoctCh = polyChannels(IN_MASTER_VOCT);
		int masterGateCh = polyChannels(IN_MASTER_GATE);
		int masterGateGlobal = (masterGateCh > 0 && inputs[IN_MASTER_GATE].getVoltage(0) > 0.5f) ? 1 : 0;
		(void) masterGateGlobal;

		float baseByCh[4][16] = {};
		float oscOutVal[4][16] = {};
		float mixL = 0.f, mixR = 0.f;

		for (int c = 0; c < 4; c++) {
			const OscSettings& cfg = osc[(size_t) c];
			ChanState& st = chanState[(size_t) c];

			// Resolve this oscillator's channel set.
			struct ChanSrc { int globalCh; int localCh; };
			std::vector<ChanSrc> chans;
			bool monoOverride = connected(IN_VOCT + c) || connected(IN_GATE + c);
			if (monoOverride) {
				chans.push_back({0, 0});
			} else if (routingMode == 1) { // Broadcast
				int n = std::max(polyPitchCh, polyGateCh);
				for (int g = 0; g < n && g < 16; g++) chans.push_back({g, g});
				if (chans.empty()) chans.push_back({0, 0});
			} else if (routingMode == 2) { // Blocks of 4
				int start = c * 4;
				int n = std::max(polyPitchCh, polyGateCh);
				for (int k = 0; k < 4; k++) {
					int g = start + k;
					if (g < n) chans.push_back({g, k});
				}
				if (chans.empty()) chans.push_back({0, 0});
			} else { // Distribute
				int n = std::max(polyPitchCh, polyGateCh);
				if (c < n) chans.push_back({c, 0});
				else chans.push_back({0, 0});
				// Silent when its channel is absent, handled by gate logic below (no gate -> voices idle unless free running with pitch 0V... free running still sounds; acceptable: Disable via Enable).
			}
			int polyCh = std::max(1, (int) chans.size());
			int voicesParam = utClampi(cfg.voices, 1, 8);
			int voicesPerNote = utClampi(std::min(voicesParam, std::max(1, 16 / polyCh)), 1, 8);
			auto tbl = tableAt(cfg.wavetable);
			auto mtbl = tableAt(cfg.morphTarget);
			if (!mtbl) mtbl = tbl;

			float posBase = cfg.position;
			float morphBase = cfg.morph;
			bool stackAll = cfg.unison || cfg.chordMode || voicesPerNote == 1;

			// First pass: gates, envelopes, phases, base samples.
			for (auto& chSrc : chans) {
				int pch = chSrc.localCh;
				int gch = chSrc.globalCh;
				float ownGateV = monoOverride ? inputVolts(IN_GATE + c, 0) : inputVolts(IN_POLY_GATE, gch);
				float mGateV = masterGateCh > 0 ? inputVolts(IN_MASTER_GATE, std::min(gch, masterGateCh - 1)) : (inputs[IN_MASTER_GATE].isConnected() ? inputs[IN_MASTER_GATE].getVoltage() : 0.f);
				bool gateHigh = ownGateV >= 1.f || mGateV >= 1.f;
				// In Distribute mode with no cable channel for this osc, treat as silent unless free-running pitch source exists via mono/master.
				if (!monoOverride && routingMode == 0 && gch >= std::max(polyPitchCh, polyGateCh) && !connected(IN_MASTER_GATE) && !connected(IN_MASTER_VOCT)) {
					// No signal for this oscillator: voices stay idle (unless free running from mono/master handled above).
					if (!cfg.freeRunning) gateHigh = false;
				}
				bool prevGate = st.lastPolyGate[pch];
				st.lastPolyGate[pch] = gateHigh;
				float vOct = monoOverride ? inputVolts(IN_VOCT + c, 0) : inputVolts(IN_POLY_PITCH, gch);
				float mOct = masterVoctCh > 0 ? inputVolts(IN_MASTER_VOCT, std::min(gch, masterVoctCh - 1)) : 0.f;
				float noteBase = 60.f + (float) (cfg.octave * 12) + cfg.fine / 100.f + masterTune + masterDetune / 100.f;
				float currentNote = noteBase + vOct * 12.f + mOct * 12.f;

				int baseVoiceIdx = pch * voicesPerNote;
				if (!cfg.freeRunning) {
					if (gateHigh && !prevGate) {
						if (stackAll) {
							for (int v = 0; v < voicesPerNote; v++) {
								Voice& voice = st.voices[(size_t) (baseVoiceIdx + v)];
								voice.active = true;
								voice.gate = true;
								voice.envStage = 1;
								if (voice.envLevel <= 0.f) voice.envLevel = 0.f;
								voice.note = currentNote;
								voice.age = st.nextAge++;
							}
						} else {
							int alloc = 0;
							bool found = false;
							for (int off = 0; off < voicesPerNote; off++) {
								int cand = (st.lastAllocated + 1 + off) % voicesPerNote;
								const Voice& vv = st.voices[(size_t) (baseVoiceIdx + cand)];
								if (!vv.active || vv.envStage == 3 || !vv.gate) { alloc = cand; found = true; break; }
							}
							if (!found) alloc = (st.lastAllocated + 1) % voicesPerNote;
							st.lastAllocated = alloc;
							Voice& voice = st.voices[(size_t) (baseVoiceIdx + alloc)];
							voice.active = true;
							voice.gate = true;
							voice.envStage = 1;
							if (voice.envLevel <= 0.f) voice.envLevel = 0.f;
							voice.note = currentNote;
							voice.age = st.nextAge++;
						}
					} else if (!gateHigh && prevGate) {
						for (int v = 0; v < voicesPerNote; v++) {
							Voice& voice = st.voices[(size_t) (baseVoiceIdx + v)];
							if (voice.active) { voice.gate = false; voice.envStage = 3; }
						}
					}
					if (gateHigh) {
						for (int v = 0; v < voicesPerNote; v++) {
							Voice& voice = st.voices[(size_t) (baseVoiceIdx + v)];
							if (voice.active && voice.gate) voice.note = currentNote;
						}
					}
				} else {
					for (int v = 0; v < voicesPerNote; v++) {
						Voice& voice = st.voices[(size_t) (baseVoiceIdx + v)];
						voice.active = true;
						voice.gate = true;
						voice.envStage = 2;
						voice.envLevel = 1.f;
						voice.note = currentNote;
					}
				}

				float posCV = monoOverride ? inputVolts(IN_POSITION + c, 0) : inputVolts(IN_POSITION + c, 0);
				float pos = utClampf(posBase + posCV * 0.1f, 0.f, 1.f);
				float attackStep = 1.f / std::max(0.001f, attackMsOf(cfg.attackFrac) / 1000.f) / sr;
				float releaseStep = 1.f / std::max(0.001f, releaseMsOf(cfg.releaseFrac) / 1000.f) / sr;

				float baseSample = 0.f;
				int activeCount = 0;
				for (int v = 0; v < voicesPerNote; v++) {
					Voice& voice = st.voices[(size_t) (baseVoiceIdx + v)];
					if (!voice.active) continue;
					if (voice.envStage == 1) {
						voice.envLevel = std::min(1.f, voice.envLevel + attackStep);
						if (voice.envLevel >= 1.f) voice.envStage = 2;
					} else if (voice.envStage == 3) {
						voice.envLevel = std::max(0.f, voice.envLevel - releaseStep);
						if (voice.envLevel <= 0.0001f) { voice.envStage = 0; voice.active = false; voice.envLevel = 0.f; }
					} else if (voice.envStage == 0) {
						voice.envLevel = 0.f;
					}
					if (!voice.active) continue;
					float note = voice.note;
					if (cfg.unison && voicesPerNote > 1) {
						float tt = (float) v / (float) std::max(1, voicesPerNote - 1) - 0.5f;
						note += tt * 2.f * cfg.detune / 100.f;
						(void) tt;
						// Implemented below in second pass via voice index; phase uses detuned note here for base approx.
					}
					if (cfg.chordMode) {
						int ci = utClampi(cfg.chordType, 0, 11);
						note += (float) kChordIntervals[ci][v % std::max(1, kChordSizes[ci])];
					}
					float freq = 440.f * std::pow(2.f, (note - 69.f) / 12.f);
					voice.phase += (double) (freq / sr);
					if (voice.phase >= 1.0) voice.phase -= std::floor(voice.phase);
					if (cfg.subLevel > 0.f) {
						float subFreq = 440.f * std::pow(2.f, (note - 69.f + (float) (cfg.subOctave * 12)) / 12.f);
						voice.subPhase += (double) (subFreq / sr);
						if (voice.subPhase >= 1.0) voice.subPhase -= std::floor(voice.subPhase);
					}
					float s1 = sampleWavetable(tbl.get(), voice.phase, pos);
					float s2 = sampleWavetable(mtbl.get(), voice.phase, pos);
					(void) s2;
					(void) morphBase;
					float s = s1; // first pass ignores morph blend (base only used for FM/ring sources)
					if (cfg.subLevel > 0.f) {
						float sub = voice.subPhase < 0.5 ? 1.f : -1.f;
						s += sub * cfg.subLevel;
					}
					baseSample += s * voice.envLevel;
					activeCount++;
				}
				if (activeCount > 0) baseSample /= (float) activeCount;
				baseByCh[c][pch] = utClampf(baseSample, -1.f, 1.f);
			}

			// Second pass: FM, ring, spread, level, warmth, outputs.
			if (!cfg.enable) {
				for (auto& chSrc : chans) {
					oscOutVal[c][chSrc.localCh] = 0.f;
					lastOscOut[c][chSrc.localCh] = 0.f;
				}
				continue;
			}
			for (auto& chSrc : chans) {
				int pch = chSrc.localCh;
				int gch = chSrc.globalCh;
				float posCV = inputVolts(IN_POSITION + c, 0);
				float pos = utClampf(posBase + posCV * 0.1f, 0.f, 1.f);
				float morphCV = monoOverride ? inputVolts(IN_MORPHCV + c, 0) : inputVolts(IN_MORPHCV + c, 0);
				float morph = utClampf(morphBase + morphCV * 0.1f, 0.f, 1.f);
				float extFM = inputVolts(IN_FM + c, 0) / 5.f;
				float internalFM = 0.f;
				if (cfg.fmSource >= 1 && cfg.fmSource <= 4) {
					int srcOsc = cfg.fmSource - 1;
					internalFM = (srcOsc == c) ? baseByCh[c][pch] : lastOscOut[srcOsc][std::min(pch, 15)];
				}
				float ringSrc = 1.f;
				if (cfg.ringSource >= 1 && cfg.ringSource <= 4) {
					int srcOsc = cfg.ringSource - 1;
					ringSrc = (srcOsc == c) ? baseByCh[c][pch] : lastOscOut[srcOsc][std::min(pch, 15)];
				}
				int baseVoiceIdx = pch * voicesPerNote;
				float chL = 0.f, chR = 0.f;
				int activeCount = 0;
				for (int v = 0; v < voicesPerNote; v++) {
					const Voice& voice = st.voices[(size_t) (baseVoiceIdx + v)];
					if (!voice.active) continue;
					float env = voice.envLevel;
					float pm = (extFM + internalFM * 0.2f) * cfg.fmAmount;
					double lookupPhase = voice.phase + (double) pm;
					float s1 = sampleWavetable(tbl.get(), lookupPhase, pos);
					float s2 = sampleWavetable(mtbl.get(), lookupPhase, pos);
					float s = s1 * (1.f - morph) + s2 * morph;
					if (cfg.subLevel > 0.f) {
						float sub = voice.subPhase < 0.5 ? 1.f : -1.f;
						s += sub * cfg.subLevel;
					}
					if (cfg.ringSource >= 1 && cfg.ringSource <= 4) {
						float ma = cfg.ringAmount;
						s = s * (1.f - ma) + (s * ringSrc) * ma;
					}
					s *= env;
					float voicePan;
					if (cfg.unison && voicesPerNote > 1) {
						float tt = (float) v / (float) std::max(1, voicesPerNote - 1);
						voicePan = 0.5f + (tt - 0.5f) * cfg.spread;
					} else {
						voicePan = 0.5f + ((float) c - 1.5f) / 3.f * cfg.spread * 0.5f;
					}
					voicePan = utClampf(voicePan, 0.f, 1.f);
					chL += s * (1.f - voicePan);
					chR += s * voicePan;
					activeCount++;
				}
				if (activeCount > 0) { chL /= (float) activeCount; chR /= (float) activeCount; }
				float levCV = 1.f;
				if (connected(IN_LEVELCV + c)) levCV = utClampf(inputVolts(IN_LEVELCV + c, 0) / 10.f, 0.f, 1.f);
				float lev = cfg.level * levCV;
				chL = utClampf(chL * lev, -1.f, 1.f);
				chR = utClampf(chR * lev, -1.f, 1.f);
				float oscOut = (chL + chR) * 0.5f;
				if (warmthActive) {
					oscOut = std::tanh(oscOut * warmthDrive) / warmthNorm;
					double lp = st.warmthLP[pch];
					lp += (oscOut - lp) * warmthCutoff;
					if (!std::isfinite(lp)) lp = 0.0;
					lp = utClampf((float) lp, -1.f, 1.f);
					st.warmthLP[pch] = lp;
					oscOut = (float) lp;
				} else {
					if (!std::isfinite(oscOut)) oscOut = 0.f;
					oscOut = utClampf(oscOut, -1.f, 1.f);
					st.warmthLP[pch] = oscOut;
				}
				oscOutVal[c][pch] = oscOut;
				lastOscOut[c][pch] = oscOut;
				mixL += chL;
				mixR += chR;
				(void) gch;
			}
		}

		// Master mix with warmth, scaled to Rack volts (x5).
		mixL = utClampf(mixL * masterVol, -1.f, 1.f);
		mixR = utClampf(mixR * masterVol, -1.f, 1.f);
		if (warmthActive) {
			float l = std::tanh(mixL * warmthDrive) / warmthNorm;
			float r = std::tanh(mixR * warmthDrive) / warmthNorm;
			warmthLPLeft += (l - warmthLPLeft) * warmthCutoff;
			warmthLPRight += (r - warmthLPRight) * warmthCutoff;
			if (!std::isfinite(warmthLPLeft)) warmthLPLeft = 0.0;
			if (!std::isfinite(warmthLPRight)) warmthLPRight = 0.0;
			mixL = utClampf((float) warmthLPLeft, -1.f, 1.f);
			mixR = utClampf((float) warmthLPRight, -1.f, 1.f);
		} else {
			warmthLPLeft = mixL;
			warmthLPRight = mixR;
		}
		outputs[OUT_MIX].setVoltage(utClampf((mixL + mixR) * 0.5f * 5.f, -10.f, 10.f));
		outputs[OUT_MIX_L].setVoltage(utClampf(mixL * 5.f, -10.f, 10.f));
		outputs[OUT_MIX_R].setVoltage(utClampf(mixR * 5.f, -10.f, 10.f));

		for (int c = 0; c < 4; c++) {
			int n = prevOscChannels[c];
			// Channel count mirrors the last processed poly count for this osc (at least 1).
			int want = 1;
			// Recompute from current routing inputs (cheap poly channel counts).
			bool monoOverride = connected(IN_VOCT + c) || connected(IN_GATE + c);
			if (monoOverride) want = 1;
			else if (routingMode == 1) want = std::max(1, std::min(16, std::max(polyPitchCh, polyGateCh)));
			else if (routingMode == 2) {
				int start = c * 4;
				int avail = std::max(polyPitchCh, polyGateCh) - start;
				want = utClampi(avail, 1, 4);
			} else want = 1;
			if (want != n) {
				outputs[OUT_OSC + c].setChannels(want);
				prevOscChannels[c] = want;
			}
			for (int pch = 0; pch < want; pch++)
				outputs[OUT_OSC + c].setVoltage(utClampf(oscOutVal[c][pch] * 5.f, -10.f, 10.f), pch);
		}
	}

	float attackMsOf(float frac) const { return 0.001f * std::pow(5000.f, utClamp01(frac)); }
	float releaseMsOf(float frac) const { return 0.001f * std::pow(10000.f, utClamp01(frac)); }

	std::string getStatusText() {
		int sel = selectedOsc();
		const OscSettings& s = osc[(size_t) sel];
		std::string tbl = tableDisplayName(s.wavetable);
		return string::f("Oscillator %d %s Morph %.0f%%", sel + 1, tbl.c_str(), (double) std::round(s.morph * 100.f));
	}

	void onReset() override {
		Module::onReset();
		for (auto& st : chanState) st = ChanState();
		for (int c = 0; c < 4; c++) for (int k = 0; k < 16; k++) lastOscOut[c][k] = 0.f;
		warmthLPLeft = warmthLPRight = 0.0;
		snapA = Snapshot();
		snapB = Snapshot();
		syncEditorFromOsc(0);
	}

	json_t* oscToJson(const OscSettings& s) {
		json_t* o = json_object();
		json_object_set_new(o, "enable", json_boolean(s.enable));
		json_object_set_new(o, "wavetable", json_integer(s.wavetable));
		{
			std::string wc, wn, mc, mn;
			tableKey(s.wavetable, wc, wn);
			if (!wn.empty()) {
				json_object_set_new(o, "wavetableCategory", json_string(wc.c_str()));
				json_object_set_new(o, "wavetableName", json_string(wn.c_str()));
			}
			tableKey(s.morphTarget, mc, mn);
			if (!mn.empty()) {
				json_object_set_new(o, "morphCategory", json_string(mc.c_str()));
				json_object_set_new(o, "morphName", json_string(mn.c_str()));
			}
		}
		json_object_set_new(o, "position", json_real(s.position));
		json_object_set_new(o, "morph", json_real(s.morph));
		json_object_set_new(o, "morphTarget", json_integer(s.morphTarget));
		json_object_set_new(o, "octave", json_integer(s.octave));
		json_object_set_new(o, "fine", json_real(s.fine));
		json_object_set_new(o, "voices", json_integer(s.voices));
		json_object_set_new(o, "unison", json_boolean(s.unison));
		json_object_set_new(o, "detune", json_real(s.detune));
		json_object_set_new(o, "spread", json_real(s.spread));
		json_object_set_new(o, "chordMode", json_boolean(s.chordMode));
		json_object_set_new(o, "chordType", json_integer(s.chordType));
		json_object_set_new(o, "subLevel", json_real(s.subLevel));
		json_object_set_new(o, "subOctave", json_integer(s.subOctave));
		json_object_set_new(o, "fmAmount", json_real(s.fmAmount));
		json_object_set_new(o, "fmSource", json_integer(s.fmSource));
		json_object_set_new(o, "ringAmount", json_real(s.ringAmount));
		json_object_set_new(o, "ringSource", json_integer(s.ringSource));
		json_object_set_new(o, "attackFrac", json_real(s.attackFrac));
		json_object_set_new(o, "releaseFrac", json_real(s.releaseFrac));
		json_object_set_new(o, "level", json_real(s.level));
		json_object_set_new(o, "freeRunning", json_boolean(s.freeRunning));
		return o;
	}
	bool oscFromJson(json_t* o, OscSettings& s) {
		if (!o || !json_is_object(o)) return false;
		json_t* f;
		if ((f = json_object_get(o, "enable"))) s.enable = json_is_true(f);
		if ((f = json_object_get(o, "wavetable")) && json_is_integer(f)) s.wavetable = utClampi((int) json_integer_value(f), 0, 4096);
		if ((f = json_object_get(o, "position")) && json_is_number(f)) s.position = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "morph")) && json_is_number(f)) s.morph = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "morphTarget")) && json_is_integer(f)) s.morphTarget = utClampi((int) json_integer_value(f), 0, 4096);
		{
			std::string wc, wn, mc, mn;
			json_t* fv;
			if ((fv = json_object_get(o, "wavetableCategory")) && json_is_string(fv)) wc = json_string_value(fv);
			if ((fv = json_object_get(o, "wavetableName")) && json_is_string(fv)) wn = json_string_value(fv);
			if (!wn.empty()) {
				int r = resolveTableIndex(wc, wn);
				if (r >= 0) s.wavetable = r;
			}
			if ((fv = json_object_get(o, "morphCategory")) && json_is_string(fv)) mc = json_string_value(fv);
			if ((fv = json_object_get(o, "morphName")) && json_is_string(fv)) mn = json_string_value(fv);
			if (!mn.empty()) {
				int r = resolveTableIndex(mc, mn);
				if (r >= 0) s.morphTarget = r;
			}
		}
		if ((f = json_object_get(o, "octave")) && json_is_integer(f)) s.octave = utClampi((int) json_integer_value(f), -4, 4);
		if ((f = json_object_get(o, "fine")) && json_is_number(f)) s.fine = utClampf((float) json_number_value(f), -100.f, 100.f);
		if ((f = json_object_get(o, "voices")) && json_is_integer(f)) s.voices = utClampi((int) json_integer_value(f), 1, 8);
		if ((f = json_object_get(o, "unison"))) s.unison = json_is_true(f);
		if ((f = json_object_get(o, "detune")) && json_is_number(f)) s.detune = utClampf((float) json_number_value(f), 0.f, 100.f);
		if ((f = json_object_get(o, "spread")) && json_is_number(f)) s.spread = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "chordMode"))) s.chordMode = json_is_true(f);
		if ((f = json_object_get(o, "chordType")) && json_is_integer(f)) s.chordType = utClampi((int) json_integer_value(f), 0, 11);
		if ((f = json_object_get(o, "subLevel")) && json_is_number(f)) s.subLevel = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "subOctave")) && json_is_integer(f)) s.subOctave = utClampi((int) json_integer_value(f), -2, 0);
		if ((f = json_object_get(o, "fmAmount")) && json_is_number(f)) s.fmAmount = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "fmSource")) && json_is_integer(f)) s.fmSource = utClampi((int) json_integer_value(f), 0, 4);
		if ((f = json_object_get(o, "ringAmount")) && json_is_number(f)) s.ringAmount = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "ringSource")) && json_is_integer(f)) s.ringSource = utClampi((int) json_integer_value(f), 0, 4);
		if ((f = json_object_get(o, "attackFrac")) && json_is_number(f)) s.attackFrac = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "releaseFrac")) && json_is_number(f)) s.releaseFrac = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "level")) && json_is_number(f)) s.level = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "freeRunning"))) s.freeRunning = json_is_true(f);
		return true;
	}
	json_t* snapshotToJson(const Snapshot& snap) {
		if (!snap.has) return nullptr;
		json_t* o = json_object();
		json_t* oscs = json_array();
		for (int c = 0; c < 4; c++) json_array_append_new(oscs, oscToJson(snap.oscs[(size_t) c]));
		json_object_set_new(o, "oscs", oscs);
		json_object_set_new(o, "masterVol", json_real(snap.masterVol));
		json_object_set_new(o, "masterTune", json_real(snap.masterTune));
		json_object_set_new(o, "masterDetune", json_real(snap.masterDetune));
		json_object_set_new(o, "warmth", json_real(snap.warmth));
		return o;
	}
	bool snapshotFromJson(json_t* o, Snapshot& snap) {
		if (!o || !json_is_object(o)) return false;
		snap = Snapshot();
		json_t* oscs = json_object_get(o, "oscs");
		if (oscs && json_is_array(oscs)) {
			size_t n = std::min(json_array_size(oscs), (size_t) 4);
			for (size_t i = 0; i < n; i++) oscFromJson(json_array_get(oscs, i), snap.oscs[i]);
		}
		json_t* f;
		if ((f = json_object_get(o, "masterVol")) && json_is_number(f)) snap.masterVol = utClamp01((float) json_number_value(f));
		if ((f = json_object_get(o, "masterTune")) && json_is_number(f)) snap.masterTune = utClampf((float) json_number_value(f), -24.f, 24.f);
		if ((f = json_object_get(o, "masterDetune")) && json_is_number(f)) snap.masterDetune = utClampf((float) json_number_value(f), 0.f, 100.f);
		if ((f = json_object_get(o, "warmth")) && json_is_number(f)) snap.warmth = utClampf((float) json_number_value(f), 0.f, 100.f);
		snap.has = true;
		return true;
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "formatVersion", json_integer(1));
		json_t* oscsJ = json_array();
		for (int c = 0; c < 4; c++) json_array_append_new(oscsJ, oscToJson(osc[(size_t) c]));
		json_object_set_new(rootJ, "oscs", oscsJ);
		json_object_set_new(rootJ, "routingMode", json_integer(routingMode));
		if (auto* j = snapshotToJson(snapA)) json_object_set_new(rootJ, "snapA", j);
		if (auto* j = snapshotToJson(snapB)) json_object_set_new(rootJ, "snapB", j);
		return rootJ;
	}
	void dataFromJson(json_t* rootJ) override {
		if (!rootJ) return;
		json_t* oscsJ = json_object_get(rootJ, "oscs");
		if (oscsJ && json_is_array(oscsJ)) {
			size_t n = std::min(json_array_size(oscsJ), (size_t) 4);
			for (size_t i = 0; i < n; i++) oscFromJson(json_array_get(oscsJ, i), osc[i]);
		}
		json_t* rm = json_object_get(rootJ, "routingMode");
		if (rm && json_is_integer(rm)) routingMode = utClampi((int) json_integer_value(rm), 0, 2);
		json_t* sa = json_object_get(rootJ, "snapA");
		if (sa) snapshotFromJson(sa, snapA);
		json_t* sb = json_object_get(rootJ, "snapB");
		if (sb) snapshotFromJson(sb, snapB);
		syncEditorFromOsc(selectedOsc());
	}

	void loadUserWavetableDialog() {
		char* path = osdialog_file(OSDIALOG_OPEN, NULL, NULL, NULL);
		if (!path) return;
		int idx = addUserTable(path);
		free(path);
		if (idx >= 0) {
			params[OSC_WAVETABLE_PARAM].setValue((float) idx);
			writeEditorToOsc(selectedOsc());
		}
	}
	void loadUserWavetableFolderDialog() {
		char* path = osdialog_file(OSDIALOG_OPEN_DIR, NULL, NULL, NULL);
		if (!path) return;
		std::string dir = path;
		free(path);
		std::vector<TableRef> found;
		scanWavDir(dir, "", found);
		std::vector<std::string> files;
		for (auto& r : found) files.push_back(r.path);
		std::sort(files.begin(), files.end());
		for (auto& fp : files) addUserTable(fp);
	}

};

// Out-of-class definitions required for odr-use of the constexpr tables
// (Windows/MinGW linker); initializers live in the class declaration.
constexpr int QuadWaveTable::kChordIntervals[12][4];
constexpr int QuadWaveTable::kChordSizes[12];

struct ReadOnlyTextField : ui::TextField {
	std::string lockedText;
	void setLockedText(const std::string& s) {
		if (lockedText == s) return;
		lockedText = s;
		setText(s);
	}
	void step() override {
		if (text != lockedText)
			setText(lockedText);
		ui::TextField::step();
	}
	void onSelectText(const SelectTextEvent& e) override { (void) e; }

	// Read-only status display: never become Rack's selected widget, because
	// while a ui::TextField is selected RackAccess disables its keyboard
	// commands, including Command+Enter for the module menu.
	void onButton(const ButtonEvent& e) override {
		if (e.button == GLFW_MOUSE_BUTTON_LEFT) {
			// Consuming with a NULL target makes EventState clear selectedWidget.
			e.consume(NULL);
			return;
		}
		if (e.button == GLFW_MOUSE_BUTTON_RIGHT && e.action == GLFW_PRESS) {
			// Right-clicking a read-only status display opens the module menu.
			if (ModuleWidget* mw = getAncestorOfType<ModuleWidget>()) {
				if (mw->module) {
					mw->createContextMenu();
					e.consume(this);
					return;
				}
			}
		}
		ui::TextField::onButton(e);
	}

	void onSelectKey(const SelectKeyEvent& e) override {
		// If this field was selected earlier, restore the module menu shortcut.
		bool menuKey = e.isKeyCommand(GLFW_KEY_ENTER, RACK_MOD_CTRL)
			|| e.isKeyCommand(GLFW_KEY_KP_ENTER, RACK_MOD_CTRL);
#if defined ARCH_MAC
		menuKey = menuKey || e.isKeyCommand(GLFW_KEY_ENTER, GLFW_MOD_CONTROL)
			|| e.isKeyCommand(GLFW_KEY_KP_ENTER, GLFW_MOD_CONTROL);
#endif
		if (e.action == GLFW_PRESS && menuKey) {
			APP->event->setSelectedWidget(NULL);
			if (ModuleWidget* mw = getAncestorOfType<ModuleWidget>())
				mw->createContextMenu();
			e.consume(this);
			return;
		}
		ui::TextField::onSelectKey(e);
	}
};


struct QuadWaveTableWidget : ModuleWidget {
	ReadOnlyTextField* statusField = NULL;
	void step() override {
		ModuleWidget::step();
		auto* m = dynamic_cast<QuadWaveTable*>(module);
		if (m && statusField) {
			std::string s = m->getStatusText();
			if (s != statusField->lockedText)
				statusField->setLockedText(s);
		}
	}

	QuadWaveTableWidget(QuadWaveTable* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/QuadWaveTable.svg")));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Header: oscillator selector, enable, free running, status field
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(45.f, 36.f), module, QuadWaveTable::OSC_SELECTOR_PARAM));
		addParam(createParamCentered<CKSS>(Vec(110.f, 36.f), module, QuadWaveTable::OSC_ENABLE_PARAM));
		addParam(createParamCentered<CKSS>(Vec(175.f, 36.f), module, QuadWaveTable::OSC_FREE_RUNNING_PARAM));
		statusField = createWidget<ReadOnlyTextField>(Vec(210.f, 26.f));
		statusField->box.size = Vec(320.f, 20.f);
		statusField->placeholder = "Oscillator status";
		statusField->setLockedText(module ? module->getStatusText() : "Oscillator 1");
		addChild(statusField);

		// Wavetable row
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(60.f, 78.f), module, QuadWaveTable::OSC_WAVETABLE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(190.f, 78.f), module, QuadWaveTable::OSC_POSITION_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(320.f, 78.f), module, QuadWaveTable::OSC_MORPH_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(450.f, 78.f), module, QuadWaveTable::OSC_MORPH_TARGET_PARAM));

		// Pitch / unison row
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(45.f, 118.f), module, QuadWaveTable::OSC_OCTAVE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(125.f, 118.f), module, QuadWaveTable::OSC_FINE_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(205.f, 118.f), module, QuadWaveTable::OSC_VOICES_PARAM));
		addParam(createParamCentered<CKSS>(Vec(285.f, 118.f), module, QuadWaveTable::OSC_UNISON_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(365.f, 118.f), module, QuadWaveTable::OSC_DETUNE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(445.f, 118.f), module, QuadWaveTable::OSC_SPREAD_PARAM));

		// Chord / sub / FM row
		addParam(createParamCentered<CKSS>(Vec(45.f, 158.f), module, QuadWaveTable::OSC_CHORD_MODE_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(125.f, 158.f), module, QuadWaveTable::OSC_CHORD_TYPE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(205.f, 158.f), module, QuadWaveTable::OSC_SUB_LEVEL_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(285.f, 158.f), module, QuadWaveTable::OSC_SUB_OCTAVE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(365.f, 158.f), module, QuadWaveTable::OSC_FM_AMOUNT_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(445.f, 158.f), module, QuadWaveTable::OSC_FM_SOURCE_PARAM));

		// Ring / envelope / level row
		addParam(createParamCentered<RoundBlackKnob>(Vec(45.f, 198.f), module, QuadWaveTable::OSC_RING_AMOUNT_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(125.f, 198.f), module, QuadWaveTable::OSC_RING_SOURCE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(205.f, 198.f), module, QuadWaveTable::OSC_ATTACK_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(285.f, 198.f), module, QuadWaveTable::OSC_RELEASE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(365.f, 198.f), module, QuadWaveTable::OSC_LEVEL_PARAM));

		// Master row
		addParam(createParamCentered<RoundBlackKnob>(Vec(45.f, 238.f), module, QuadWaveTable::MASTER_VOLUME_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(125.f, 238.f), module, QuadWaveTable::MASTER_TUNE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(205.f, 238.f), module, QuadWaveTable::MASTER_DETUNE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(285.f, 238.f), module, QuadWaveTable::WARMTH_PARAM));
		addParam(createParamCentered<VCVButton>(Vec(365.f, 238.f), module, QuadWaveTable::CAPTURE_A_PARAM));
		addParam(createParamCentered<VCVButton>(Vec(445.f, 238.f), module, QuadWaveTable::CAPTURE_B_PARAM));

		// Preset morph row
		addParam(createParamCentered<RoundBlackKnob>(Vec(60.f, 272.f), module, QuadWaveTable::PRESET_MORPH_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(170.f, 272.f), module, QuadWaveTable::MORPH_CURVE_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(280.f, 272.f), module, QuadWaveTable::MORPH_STEPS_PARAM));

		// Poly/master/morph jack band, then mix outputs grouped
		// (tab order: Mix, Mix L, Mix R adjacent — not split by inputs)
		addInput(createInputCentered<PJ301MPort>(Vec(45.f, 306.f), module, QuadWaveTable::IN_POLY_PITCH));
		addInput(createInputCentered<PJ301MPort>(Vec(120.f, 306.f), module, QuadWaveTable::IN_POLY_GATE));
		addInput(createInputCentered<PJ301MPort>(Vec(195.f, 306.f), module, QuadWaveTable::IN_MASTER_VOCT));
		addInput(createInputCentered<PJ301MPort>(Vec(270.f, 306.f), module, QuadWaveTable::IN_MASTER_GATE));
		addInput(createInputCentered<PJ301MPort>(Vec(345.f, 306.f), module, QuadWaveTable::IN_MORPH_CV));
		addOutput(createOutputCentered<PJ301MPort>(Vec(420.f, 306.f), module, QuadWaveTable::OUT_MIX));
		addOutput(createOutputCentered<PJ301MPort>(Vec(465.f, 306.f), module, QuadWaveTable::OUT_MIX_L));
		addOutput(createOutputCentered<PJ301MPort>(Vec(510.f, 306.f), module, QuadWaveTable::OUT_MIX_R));

		// Per-oscillator mono jack rows (V/Oct, Gate, FM, Position, Morph, Level CV, Out)
		for (int i = 0; i < 4; i++) {
			float y = 336.f + (float) i * 24.f;
			addInput(createInputCentered<PJ301MPort>(Vec(45.f, y), module, QuadWaveTable::IN_VOCT + i));
			addInput(createInputCentered<PJ301MPort>(Vec(120.f, y), module, QuadWaveTable::IN_GATE + i));
			addInput(createInputCentered<PJ301MPort>(Vec(195.f, y), module, QuadWaveTable::IN_FM + i));
			addInput(createInputCentered<PJ301MPort>(Vec(270.f, y), module, QuadWaveTable::IN_POSITION + i));
			addInput(createInputCentered<PJ301MPort>(Vec(345.f, y), module, QuadWaveTable::IN_MORPHCV + i));
			addInput(createInputCentered<PJ301MPort>(Vec(420.f, y), module, QuadWaveTable::IN_LEVELCV + i));
			addOutput(createOutputCentered<PJ301MPort>(Vec(495.f, y), module, QuadWaveTable::OUT_OSC + i));
		}
	}

	void appendContextMenu(Menu* menu) override {
		auto* m = dynamic_cast<QuadWaveTable*>(module);
		if (!m) return;
		menu->addChild(new MenuSeparator);
		menu->addChild(createSubmenuItem("Poly routing mode", m->routingMode == 1 ? "Broadcast" : (m->routingMode == 2 ? "Blocks" : "Distribute"), [=](Menu* sub) {
			sub->addChild(createMenuItem("Distribute (ch 1-4 to Osc 1-4)", m->routingMode == 0 ? "On" : "", [=]() { m->routingMode = 0; }));
			sub->addChild(createMenuItem("Broadcast (all channels to all oscillators)", m->routingMode == 1 ? "On" : "", [=]() { m->routingMode = 1; }));
			sub->addChild(createMenuItem("Blocks (4 channels per oscillator)", m->routingMode == 2 ? "On" : "", [=]() { m->routingMode = 2; }));
		}));
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuItem("Load wavetable (.wav)...", "", [=]() { m->loadUserWavetableDialog(); }));
		menu->addChild(createMenuItem("Load wavetable folder...", "", [=]() { m->loadUserWavetableFolderDialog(); }));
	}
};

Model* modelQuadWaveTable = createModel<QuadWaveTable, QuadWaveTableWidget>("QuadWaveTable");
