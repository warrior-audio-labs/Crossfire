#include "plugin.hpp"
#include "FxRackPort.hpp"
#include "CrossfireExpanderMessages.hpp"
#include "MantraBridge.hpp"
#include <osdialog.h>
#include <algorithm>
#include <cmath>
#include <mutex>

static float sanitizef(float x) {
	return std::isfinite(x) ? x : 0.f;
}
static float clampf(float x, float lo, float hi) {
	return x < lo ? lo : (x > hi ? hi : x);
}
static int clampi(int v, int lo, int hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}
static float dbToLinear(float db) {
	return db <= -90.f ? 0.f : std::pow(10.f, db / 20.f);
}
static float centreSnap(float v, float centre) {
	return std::fabs(v - centre) <= 0.01f ? centre : v;
}

// ---------------- Quantities (FD16 copies) ----------------

struct GainDbParamQuantity : ParamQuantity {
	float getDisplayValue() override {
		return getValue();
	}
	void setDisplayValue(float displayValue) override {
		setValue(clamp(sanitizef(displayValue), getMinValue(), getMaxValue()));
	}
	std::string getUnit() override {
		return " dB";
	}
	std::string getDisplayValueString() override {
		float v = getValue();
		if (v <= getMinValue() + 0.01f)
			return "-inf";
		return string::f("%.1f", v);
	}
};

struct PanParamQuantity : ParamQuantity {
	float getDisplayValue() override {
		return clampf(sanitizef(getValue()), -1.f, 1.f) * 100.f;
	}
	void setDisplayValue(float displayValue) override {
		setValue(clampf(sanitizef(displayValue) / 100.f, -1.f, 1.f));
	}
	std::string getDisplayValueString() override {
		float v = clampf(sanitizef(getValue()), -1.f, 1.f);
		int pct = (int) std::round(std::fabs(v) * 100.f);
		if (pct <= 0)
			return "Center";
		if (v < 0.f)
			return string::f("%d%% left", pct);
		return string::f("%d%% right", pct);
	}
};

// Channel crossfader: percent A-to-B with the silent centre marked.
struct ChannelCrossfaderQuantity : ParamQuantity {
	float getDisplayValue() override {
		return clampf(sanitizef(getValue()), 0.f, 1.f) * 100.f;
	}
	std::string getDisplayValueString() override {
		float p = clampf(sanitizef(getValue()), 0.f, 1.f);
		if (std::fabs(p - 0.5f) <= 0.01f)
			return "50% A-to-B, silence at centre";
		return string::f("%d%% A-to-B", (int) std::lround(p * 100.f));
	}
	void setDisplayValue(float displayValue) override {
		setValue(clampf(sanitizef(displayValue) / 100.f, 0.f, 1.f));
	}
};

// Exponential Hz quantity over a normalised 0-1 underlying position.
struct ExpHzQuantity : ParamQuantity {
	float expMin = 20.f;
	float expMax = 20000.f;
	float toHz(float pos) const {
		float t = clampf(sanitizef(pos), 0.f, 1.f);
		return expMin * std::pow(expMax / expMin, t);
	}
	float getDisplayValue() override {
		return toHz(getValue());
	}
	void setDisplayValue(float displayValue) override {
		float hz = clampf(sanitizef(displayValue), expMin, expMax);
		setValue(std::log(hz / expMin) / std::log(expMax / expMin));
	}
	std::string getUnit() override { return " Hz"; }
	int getDisplayPrecision() override { return 0; }
};

// Exponential Q quantity over a normalised 0-1 underlying position.
struct ExpQQuantity : ParamQuantity {
	float getDisplayValue() override {
		float t = clampf(sanitizef(getValue()), 0.f, 1.f);
		return 0.7f * std::pow(10.f / 0.7f, t);
	}
	std::string getDisplayValueString() override {
		return string::f("Q %.1f", (double) getDisplayValue());
	}
	void setDisplayValue(float displayValue) override {
		float q = clampf(sanitizef(displayValue), 0.7f, 10.f);
		setValue(std::log(q / 0.7f) / std::log(10.f / 0.7f));
	}
};

// DJ filter quantity: Flat at snapped centre, else LPF/HPF frequency.
struct DJQuantity : ParamQuantity {
	static std::string formatFreq(float hz) {
		if (hz < 1000.f)
			return string::f("%d Hz", (int) std::lround(hz));
		float khz = hz / 1000.f;
		float r = std::round(khz * 10.f) / 10.f;
		if (std::fabs(r - std::round(r)) < 0.001f)
			return string::f("%d kHz", (int) std::round(r));
		return string::f("%.1f kHz", (double) r);
	}
	float getDisplayValue() override {
		float p = clampf(sanitizef(getValue()), -1.f, 1.f);
		if (p >= 0.f)
			return 20.f * std::pow(1000.f, p);
		return 20000.f * std::pow(0.001f, std::fabs(p));
	}
	std::string getDisplayValueString() override {
		float p = clampf(sanitizef(getValue()), -1.f, 1.f);
		if (std::fabs(p) <= 0.01f)
			return "Flat";
		return std::string(p < 0.f ? "LPF " : "HPF ") + formatFreq(getDisplayValue());
	}
	void setDisplayValue(float displayValue) override {
		// Typed frequency enters on the low-pass side (negative position).
		float hz = clampf(sanitizef(displayValue), 20.f, 20000.f);
		float a = std::log(20000.f / hz) / std::log(1000.f);
		setValue(clampf(-a, -1.f, 1.f));
	}
};

// Stutter length beats quantity (exponential 0.25-4 beats).
struct BeatsQuantity : ParamQuantity {
	float getDisplayValue() override {
		float t = clampf(sanitizef(getValue()), 0.f, 1.f);
		return 0.25f * std::pow(16.f, t);
	}
	std::string getDisplayValueString() override {
		return string::f("%.2f beats", (double) getDisplayValue());
	}
	void setDisplayValue(float displayValue) override {
		float b = clampf(sanitizef(displayValue), 0.25f, 4.f);
		setValue(std::log(b / 0.25f) / std::log(16.f));
	}
};

// ---------------- Biquad helper (RBJ) ----------------

struct CfBiquad {
	float x1 = 0.f, x2 = 0.f, y1 = 0.f, y2 = 0.f;
	void reset() { x1 = x2 = y1 = y2 = 0.f; }
	float process(float in, float b0, float b1, float b2, float a1, float a2) {
		float x = sanitizef(in);
		float y = sanitizef(b0) * x + sanitizef(b1) * x1 + sanitizef(b2) * x2 - sanitizef(a1) * y1 - sanitizef(a2) * y2;
		if (!std::isfinite(y)) {
			reset();
			return 0.f;
		}
		x2 = x1;
		x1 = x;
		y2 = y1;
		y1 = y;
		return y;
	}
};

struct ChannelFilterCoeffs {
	float b0, b1, b2, a1, a2;
};

static ChannelFilterCoeffs makeCoeffs(float freqHz, float q, int mode, double sr) {
	if (!(sr > 0.0) || !std::isfinite(sr))
		sr = 44100.0;
	double f = (double) freqHz;
	double qq = (double) q;
	if (!std::isfinite(f) || f <= 0.0)
		f = 20.0;
	if (!std::isfinite(qq) || qq <= 0.0)
		qq = 0.707;
	f = std::min(f, sr * 0.45);
	qq = std::min(qq, 100.0);
	double w = 2.0 * 3.14159265358979323846 * f / sr;
	double cosw = std::cos(w);
	double alpha = std::sin(w) / (2.0 * qq);
	double b0, b1, b2;
	if (mode == 1) {
		b0 = (1.0 + cosw) * 0.5;
		b1 = -(1.0 + cosw);
		b2 = (1.0 + cosw) * 0.5;
	}
	else if (mode == 2) {
		b0 = qq * alpha;
		b1 = 0.0;
		b2 = -qq * alpha;
	}
	else {
		b0 = (1.0 - cosw) * 0.5;
		b1 = 1.0 - cosw;
		b2 = (1.0 - cosw) * 0.5;
	}
	double a0 = 1.0 + alpha;
	double a1 = -2.0 * cosw;
	double a2 = 1.0 - alpha;
	double inv = (a0 != 0.0) ? 1.0 / a0 : 0.0;
	ChannelFilterCoeffs c;
	c.b0 = (float) (b0 * inv);
	c.b1 = (float) (b1 * inv);
	c.b2 = (float) (b2 * inv);
	c.a1 = (float) (a1 * inv);
	c.a2 = (float) (a2 * inv);
	return c;
}

// ---------------- Module ----------------

struct Crossfire : Module {
	static constexpr int CHANNELS = 8;
	static constexpr int RETURNS = 4;
	static constexpr int SLOTS = 2;

	enum ChannelParam {
		CH_CROSSFADE = 0, CH_GAIN, CH_MUTE, CH_SOLO, CH_PAN, CH_FILTER_CUTOFF,
		CH_XFADE_CV_MODE, CH_XFADE_CV_AMOUNT, CH_PAN_CV_MODE, CH_PAN_CV_AMOUNT,
		CH_FILTER_CV_MODE, CH_FILTER_CV_AMOUNT, CH_PARAM_COUNT
	};
	enum ReturnParam {
		RET_LEVEL = 0, RET_MUTE, RET_PARAM_COUNT
	};
	enum FxParam {
		FX_TYPE = 0, FX_MIX,
		FX_STUTTER_DIV, FX_STUTTER_LEN, FX_STUTTER_AMT,
		FX_STUTTER_DIV_CV_MODE, FX_STUTTER_DIV_CV_AMOUNT,
		FX_STUTTER_LEN_CV_MODE, FX_STUTTER_LEN_CV_AMOUNT,
		FX_STUTTER_AMT_CV_MODE, FX_STUTTER_AMT_CV_AMOUNT,
		FX_DELAY_TIME, FX_DELAY_FEEDBACK, FX_DELAY_FB_CV_MODE, FX_DELAY_FB_CV_AMOUNT,
		FX_DELAY_FB_FILTER, FX_DELAY_DRYWET_CV_MODE, FX_DELAY_DRYWET_CV_AMOUNT,
		FX_BITCRUSHER_AMOUNT, FX_BITCRUSHER_CV_MODE, FX_BITCRUSHER_CV_AMOUNT,
		FX_REVERSE_LENGTH, FX_DJ_FILTER, FX_PARAM_COUNT
	};
	enum SelParam {
		SEL_CHANNEL_IDX = 0, SEL_FILTER_TYPE_IDX, SEL_FILTER_RESONANCE_IDX, SEL_PHASE_INVERT_IDX, SEL_PARAM_COUNT
	};
	enum MasterParam {
		MP_COMPRESSOR = 0, MP_WARMTH, MP_LEVEL, MP_MUTE, MP_PROTECTION,
		MP_DJ_FILTER, MP_DJ_CV_MODE, MP_DJ_CV_AMOUNT, MP_CROSSFADER, MP_TEMPO_DIVISION,
		MP_PARAM_COUNT
	};

	static constexpr int CHANNEL_PARAMS_BASE = 0;
	static constexpr int RETURN_PARAMS_BASE = CHANNEL_PARAMS_BASE + CHANNELS * CH_PARAM_COUNT;
	static constexpr int FX_PARAMS_BASE = RETURN_PARAMS_BASE + RETURNS * RET_PARAM_COUNT;
	static constexpr int SELECTED_PARAMS_BASE = FX_PARAMS_BASE + SLOTS * FX_PARAM_COUNT;
	static constexpr int MASTER_PARAMS_BASE = SELECTED_PARAMS_BASE + SEL_PARAM_COUNT;
	static constexpr int PARAMS_LEN_OLD = MASTER_PARAMS_BASE + MP_PARAM_COUNT;
	// Channel groups amendment (2026-12-14): appended after all existing
	// params (patch-compatible). 4 groups x (Level dB, Mute, Solo).
	static constexpr int GROUP_COUNT = 4;
	static constexpr int GROUP1_LEVEL_PARAM = PARAMS_LEN_OLD;
	static constexpr int GROUP1_MUTE_PARAM = GROUP1_LEVEL_PARAM + 1;
	static constexpr int GROUP1_SOLO_PARAM = GROUP1_MUTE_PARAM + 1;
	static constexpr int GROUP2_LEVEL_PARAM = GROUP1_SOLO_PARAM + 1;
	static constexpr int GROUP2_MUTE_PARAM = GROUP2_LEVEL_PARAM + 1;
	static constexpr int GROUP2_SOLO_PARAM = GROUP2_MUTE_PARAM + 1;
	static constexpr int GROUP3_LEVEL_PARAM = GROUP2_SOLO_PARAM + 1;
	static constexpr int GROUP3_MUTE_PARAM = GROUP3_LEVEL_PARAM + 1;
	static constexpr int GROUP3_SOLO_PARAM = GROUP3_MUTE_PARAM + 1;
	static constexpr int GROUP4_LEVEL_PARAM = GROUP3_SOLO_PARAM + 1;
	static constexpr int GROUP4_MUTE_PARAM = GROUP4_LEVEL_PARAM + 1;
	static constexpr int GROUP4_SOLO_PARAM = GROUP4_MUTE_PARAM + 1;
	static constexpr int PARAMS_LEN = GROUP4_SOLO_PARAM + 1;
	int groupAssign[16] = {}; // 0 = unassigned, 1..4 = group (channels 1-16 incl. expander)

	static constexpr int SEL_CHANNEL_PARAM = SELECTED_PARAMS_BASE + SEL_CHANNEL_IDX;
	static constexpr int SEL_FILTER_TYPE_PARAM = SELECTED_PARAMS_BASE + SEL_FILTER_TYPE_IDX;
	static constexpr int SEL_FILTER_RESONANCE_PARAM = SELECTED_PARAMS_BASE + SEL_FILTER_RESONANCE_IDX;
	static constexpr int SEL_PHASE_INVERT_PARAM = SELECTED_PARAMS_BASE + SEL_PHASE_INVERT_IDX;
	static constexpr int MASTER_COMPRESSOR_PARAM = MASTER_PARAMS_BASE + MP_COMPRESSOR;
	static constexpr int MASTER_WARMTH_PARAM = MASTER_PARAMS_BASE + MP_WARMTH;
	static constexpr int MASTER_LEVEL_PARAM = MASTER_PARAMS_BASE + MP_LEVEL;
	static constexpr int MASTER_MUTE_PARAM = MASTER_PARAMS_BASE + MP_MUTE;
	static constexpr int MASTER_PROTECTION_PARAM = MASTER_PARAMS_BASE + MP_PROTECTION;
	static constexpr int MASTER_DJ_FILTER_PARAM = MASTER_PARAMS_BASE + MP_DJ_FILTER;
	static constexpr int MASTER_DJ_CV_MODE_PARAM = MASTER_PARAMS_BASE + MP_DJ_CV_MODE;
	static constexpr int MASTER_DJ_CV_AMOUNT_PARAM = MASTER_PARAMS_BASE + MP_DJ_CV_AMOUNT;
	static constexpr int MASTER_CROSSFADER_PARAM = MASTER_PARAMS_BASE + MP_CROSSFADER;
	static constexpr int TEMPO_CLOCK_DIVISION_PARAM = MASTER_PARAMS_BASE + MP_TEMPO_DIVISION;

	static constexpr int chParamId(int c, int p) { return CHANNEL_PARAMS_BASE + c * CH_PARAM_COUNT + p; }
	static constexpr int retParamId(int r, int p) { return RETURN_PARAMS_BASE + r * RET_PARAM_COUNT + p; }
	static constexpr int fxParamId(int s, int p) { return FX_PARAMS_BASE + s * FX_PARAM_COUNT + p; }

	enum ChannelInput {
		CH_A_IN = 0, CH_B_IN, CH_XFADE_CV, CH_PAN_CV, CH_FILTER_CV, CH_INPUT_COUNT
	};
	enum ReturnInput { RET_LEFT_IN = 0, RET_RIGHT_IN, RET_INPUT_COUNT };
	enum FxCvInput {
		FXCV_STUTTER_DIV = 0, FXCV_STUTTER_LEN, FXCV_STUTTER_AMT,
		FXCV_DELAY_DRYWET, FXCV_DELAY_FEEDBACK, FXCV_BITCRUSHER, FX_CV_COUNT
	};
	static constexpr int CHANNEL_INPUTS_BASE = 0;
	static constexpr int RETURN_INPUTS_BASE = CHANNEL_INPUTS_BASE + CHANNELS * CH_INPUT_COUNT;
	static constexpr int TEMPO_CLOCK_IN = RETURN_INPUTS_BASE + RETURNS * RET_INPUT_COUNT;
	static constexpr int MASTER_DJ_FILTER_CV = TEMPO_CLOCK_IN + 1;
	static constexpr int FX_CV_INPUTS_BASE = MASTER_DJ_FILTER_CV + 1;
	static constexpr int INPUTS_LEN = FX_CV_INPUTS_BASE + SLOTS * FX_CV_COUNT;

	static constexpr int chInputId(int c, int i) { return CHANNEL_INPUTS_BASE + c * CH_INPUT_COUNT + i; }
	static constexpr int retInputId(int r, int i) { return RETURN_INPUTS_BASE + r * RET_INPUT_COUNT + i; }
	static constexpr int fxCvInputId(int s, int i) { return FX_CV_INPUTS_BASE + s * FX_CV_COUNT + i; }

	enum OutputId {
		MASTER_LEFT_OUT = 0,
		MASTER_RIGHT_OUT,
		POLY_REC_OUT,
		CH1_DIRECT_OUT,
		CH2_DIRECT_OUT,
		CH3_DIRECT_OUT,
		CH4_DIRECT_OUT,
		CH5_DIRECT_OUT,
		CH6_DIRECT_OUT,
		CH7_DIRECT_OUT,
		CH8_DIRECT_OUT,
		OUTPUTS_LEN
	};
	enum LightId { MASTER_CLIP, LIGHTS_LEN };

	// FX type indices (panel selector): 0 Off, 1 Stutter, 2 Reverse, 3 Delay, 4 DJ Filter, 5 Bitcrusher
	static constexpr int FX_OFF = 0, FX_STUTTER = 1, FX_REVERSE = 2, FX_DELAY = 3, FX_DJ = 4, FX_BITCRUSH = 5;

	static constexpr float SYNCED_BEATS[13] = {1.f / 32.f, 1.f / 16.f, 1.f / 8.f, 3.f / 16.f, 1.f / 4.f, 3.f / 8.f, 1.f / 2.f, 3.f / 4.f, 1.f, 1.5f, 2.f, 3.f, 4.f};
	static const char* syncedLabel(int step) {
		static const char* labels[13] = {"1/32", "1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "3/4", "1", "1.5", "2", "3", "4"};
		return labels[clampi(step, 0, 12)];
	}

	// Dual-mode Delay Time quantity (free ms/s or synced step), per slot.
	struct DelayTimeQuantity : ParamQuantity {
		int slot() const {
			int rel = paramId - (FX_PARAMS_BASE + FX_DELAY_TIME);
			return clampi(rel / FX_PARAM_COUNT, 0, 1);
		}
		float getDisplayValue() override {
			auto* m = dynamic_cast<Crossfire*>(module);
			float pos = clampf(sanitizef(getValue()), 0.f, 1.f);
			if (!m || m->delayMode[slot()] == 0)
				return (float) std::round(pos * 12.f);
			return std::exp(pos * std::log(2000.f));
		}
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<Crossfire*>(module);
			float pos = clampf(sanitizef(getValue()), 0.f, 1.f);
			if (!m || m->delayMode[slot()] == 0) {
				int step = clampi((int) std::round(pos * 12.f), 0, 12);
				return string::f("%s %s", syncedLabel(step), step == 8 ? "beat" : "beats");
			}
			float ms = std::exp(pos * std::log(2000.f));
			if (ms < 1000.f)
				return string::f("%d ms", (int) std::lround(ms));
			return string::f("%.2f s", (double) (ms / 1000.f));
		}
		void setDisplayValue(float displayValue) override {
			auto* m = dynamic_cast<Crossfire*>(module);
			if (!m || m->delayMode[slot()] == 0) {
				setValue(clampf(sanitizef(displayValue), 0.f, 12.f) / 12.f);
				return;
			}
			float ms = clampf(sanitizef(displayValue), 1.f, 2000.f);
			setValue(std::log(ms) / std::log(2000.f));
		}
	};

	// Master crossfader quantity reading the context-menu mode live.
	struct MasterXfaderQuantity : ParamQuantity {
		float getDisplayValue() override {
			return clampf(sanitizef(getValue()), 0.f, 1.f) * 100.f;
		}
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<Crossfire*>(module);
			float p = clampf(sanitizef(getValue()), 0.f, 1.f);
			if (m && m->masterXfaderMode == 1) {
				if (std::fabs(p) < 0.005f) return "100% FX 1";
				if (std::fabs(p - 1.f) < 0.005f) return "100% FX 2";
				if (std::fabs(p - 0.5f) < 0.005f) return "50% FX 1/FX 2";
				if (p > 0.5f) return string::f("%d%% FX 2", (int) std::lround(p * 100.f));
				return string::f("%d%% FX 1", (int) std::lround((1.f - p) * 100.f));
			}
			if (std::fabs(p) < 0.005f) return "100% Dry";
			if (std::fabs(p - 1.f) < 0.005f) return "100% Wet";
			if (std::fabs(p - 0.5f) < 0.005f) return "50% Dry/Wet";
			if (p > 0.5f) return string::f("%d%% Wet", (int) std::lround(p * 100.f));
			return string::f("%d%% Dry", (int) std::lround((1.f - p) * 100.f));
		}
		void setDisplayValue(float displayValue) override {
			setValue(clampf(sanitizef(displayValue) / 100.f, 0.f, 1.f));
		}
	};

	// Context state (not params)
	int signalMode = 0; // 0 Audio, 1 CV
	int curve = 0;      // 0 Linear, 1 Logarithmic, 2 Cut
	int panLaw = 0;     // 0 Linear, 1 -3dB, 2 -6dB
	int recordingMode = 1;
	int masterXfaderMode = 0; // 0 Dry/Wet, 1 A/B
	int delayMode[SLOTS] = {0, 0};
	int reverseType[SLOTS] = {0, 0}; // 0 Buffer-based, 1 Granular

	// Stored per-channel filter detail arrays
	int storedFilterType[CHANNELS] = {};
	std::string channelNames[CHANNELS];
	bool renamePending = false;
	int renamePendingChannel = -1;
	std::string renamePendingText;
	rack::WeakPtr<ui::TextField> renameFieldPtr;

	mantra::MantraBridge bridge;
	bool bridgeCapsWritten = false;
	float storedFilterQPos[CHANNELS] = {};
	bool storedPhaseInvert[CHANNELS] = {};

	// Smooth states
	float xfadeSmooth[CHANNELS] = {};
	float gainSmooth[CHANNELS] = {};
	float panSmooth[CHANNELS] = {};
	float filterLogFreq[CHANNELS] = {};
	float returnGainSmooth[RETURNS] = {};
	float masterGainSmooth = 1.f;
	float mixSmooth[SLOTS] = {0.5f, 0.5f};
	float xfSmooth = 1.f;

	// Tempo state
	struct SourceState {
		bool hasEdge = false;
		bool valid = false;
		double lastEdgeTime = 0.0;
		double lastInterval = 0.0;
		double heldBpm = 120.0;
		bool validNow(double now) const {
			return valid && lastInterval > 0.0 && (now - lastEdgeTime) <= 2.0 * lastInterval;
		}
		void clear() {
			hasEdge = false;
			valid = false;
			lastEdgeTime = 0.0;
			lastInterval = 0.0;
			heldBpm = 120.0;
		}
	};
	SourceState tempoSource;
	int lastTempoDivision = -1;
	dsp::SchmittTrigger tempoTrigger;
	double time = 0.0;

	// Channel filters
	CfBiquad chFilter[CHANNELS];

	// DJ filter state (shared by slot and master instances)
	struct DjState {
		CfBiquad L, R;
		float smoothLogFreq = std::log(20000.f);
		void reset() {
			L.reset();
			R.reset();
			smoothLogFreq = std::log(20000.f);
		}
	};
	DjState slotDj[SLOTS];
	DjState masterDj;

	// Native delay state
	struct DelayState {
		std::vector<float> bufL, bufR;
		int writePos = 0;
		float fbL = 0.f, fbR = 0.f;
		void clear() {
			std::fill(bufL.begin(), bufL.end(), 0.f);
			std::fill(bufR.begin(), bufR.end(), 0.f);
			writePos = 0;
			fbL = fbR = 0.f;
		}
	};
	DelayState delayState[SLOTS];
	float storedFreeMs[SLOTS] = {375.f, 375.f};
	int storedSyncedStep[SLOTS] = {8, 8};

	// Native bitcrusher state
	struct BitcrushState {
		float phaseL = 0.f, phaseR = 0.f;
		float heldL = 0.f, heldR = 0.f;
		void reset() { phaseL = phaseR = heldL = heldR = 0.f; }
	};
	BitcrushState bitcrush[SLOTS];

	// Vendored port processors (Stutter/Reverse only)
	efxrack::FxProcessor portFx[SLOTS];
	int preparedPort[SLOTS] = {-1, -1};
	bool pendingPort[SLOTS] = {false, false};
	int prevFxType[SLOTS] = {0, 0};

	// Delay-mode sync trackers (last Delay Time param value written per slot)
	float lastDelayParam[SLOTS] = {-1.f, -1.f};

	// Selected-channel sync trackers
	int lastSelected = -1;
	int lastSelType = -1;
	float lastSelQ = -1.f;
	int lastSelPhase = -1;

	std::recursive_mutex dataMutex;

	// Master compressor state (Airwindows ButterComp2 adaptation, copied from FD16)
	double compControlAposL = 1.0, compControlAnegL = 1.0;
	double compControlBposL = 1.0, compControlBnegL = 1.0;
	double compControlAposR = 1.0, compControlAnegR = 1.0;
	double compControlBposR = 1.0, compControlBnegR = 1.0;
	double compTargetposL = 1.0, compTargetnegL = 1.0;
	double compTargetposR = 1.0, compTargetnegR = 1.0;
	double compLastOutputL = 0.0, compLastOutputR = 0.0;
	bool compFlip = false;

	void resetCompressorState() {
		compControlAposL = compControlAnegL = compControlBposL = compControlBnegL = 1.0;
		compControlAposR = compControlAnegR = compControlBposR = compControlBnegR = 1.0;
		compTargetposL = compTargetnegL = compTargetposR = compTargetnegR = 1.0;
		compLastOutputL = compLastOutputR = 0.0;
		compFlip = false;
	}

	// Adapted from Airwindows ButterComp2 (Chris Johnson, MIT license).
	inline void processMasterCompressor(float& left, float& right, float amount, float sampleRate) {
		if (amount <= 0.0001f)
			return;
		double sr = (sampleRate > 0.f) ? sampleRate : 44100.f;
		double overallscale = 1.0;
		overallscale /= 44100.0;
		overallscale *= sr;

		double A = (double) clamp(amount, 0.f, 1.f);
		double inputgain = pow(10.0, (A * 14.0) / 20.0);
		double compfactor = 0.012 * (A / 135.0);
		double outputgain = inputgain;
		outputgain -= 1.0;
		outputgain /= 1.5;
		outputgain += 1.0;

		double inputSampleL = left;
		double inputSampleR = right;

		inputSampleL *= inputgain;
		inputSampleR *= inputgain;

		double divisor = compfactor / (1.0 + fabs(compLastOutputL));
		divisor /= overallscale;
		double remainder = divisor;
		divisor = 1.0 - divisor;

		double inputposL = inputSampleL + 1.0;
		if (inputposL < 0.0) inputposL = 0.0;
		double outputposL = inputposL / 2.0;
		if (outputposL > 1.0) outputposL = 1.0;
		inputposL *= inputposL;
		compTargetposL *= divisor;
		compTargetposL += (inputposL * remainder);
		double calcposL = pow((1.0 / compTargetposL), 2.0);

		double inputnegL = (-inputSampleL) + 1.0;
		if (inputnegL < 0.0) inputnegL = 0.0;
		double outputnegL = inputnegL / 2.0;
		if (outputnegL > 1.0) outputnegL = 1.0;
		inputnegL *= inputnegL;
		compTargetnegL *= divisor;
		compTargetnegL += (inputnegL * remainder);
		double calcnegL = pow((1.0 / compTargetnegL), 2.0);

		if (inputSampleL > 0) {
			if (compFlip) {
				compControlAposL *= divisor;
				compControlAposL += (calcposL * remainder);
			}
			else {
				compControlBposL *= divisor;
				compControlBposL += (calcposL * remainder);
			}
		}
		else {
			if (compFlip) {
				compControlAnegL *= divisor;
				compControlAnegL += (calcnegL * remainder);
			}
			else {
				compControlBnegL *= divisor;
				compControlBnegL += (calcnegL * remainder);
			}
		}

		divisor = compfactor / (1.0 + fabs(compLastOutputR));
		divisor /= overallscale;
		remainder = divisor;
		divisor = 1.0 - divisor;

		double inputposR = inputSampleR + 1.0;
		if (inputposR < 0.0) inputposR = 0.0;
		double outputposR = inputposR / 2.0;
		if (outputposR > 1.0) outputposR = 1.0;
		inputposR *= inputposR;
		compTargetposR *= divisor;
		compTargetposR += (inputposR * remainder);
		double calcposR = pow((1.0 / compTargetposR), 2.0);

		double inputnegR = (-inputSampleR) + 1.0;
		if (inputnegR < 0.0) inputnegR = 0.0;
		double outputnegR = inputnegR / 2.0;
		if (outputnegR > 1.0) outputnegR = 1.0;
		inputnegR *= inputnegR;
		compTargetnegR *= divisor;
		compTargetnegR += (inputnegR * remainder);
		double calcnegR = pow((1.0 / compTargetnegR), 2.0);

		if (inputSampleR > 0) {
			if (compFlip) {
				compControlAposR *= divisor;
				compControlAposR += (calcposR * remainder);
			}
			else {
				compControlBposR *= divisor;
				compControlBposR += (calcposR * remainder);
			}
		}
		else {
			if (compFlip) {
				compControlAnegR *= divisor;
				compControlAnegR += (calcnegR * remainder);
			}
			else {
				compControlBnegR *= divisor;
				compControlBnegR += (calcnegR * remainder);
			}
		}

		double totalmultiplierL;
		double totalmultiplierR;
		if (compFlip) {
			totalmultiplierL = (compControlAposL * outputposL) + (compControlAnegL * outputnegL);
			totalmultiplierR = (compControlAposR * outputposR) + (compControlAnegR * outputnegR);
		}
		else {
			totalmultiplierL = (compControlBposL * outputposL) + (compControlBnegL * outputnegL);
			totalmultiplierR = (compControlBposR * outputposR) + (compControlBnegR * outputnegR);
		}

		inputSampleL *= totalmultiplierL;
		inputSampleL /= outputgain;
		inputSampleR *= totalmultiplierR;
		inputSampleR /= outputgain;

		if (!std::isfinite(inputSampleL) || !std::isfinite(inputSampleR)
			|| !std::isfinite(totalmultiplierL) || !std::isfinite(totalmultiplierR)
			|| !std::isfinite(compTargetposL) || !std::isfinite(compTargetnegL)
			|| !std::isfinite(compTargetposR) || !std::isfinite(compTargetnegR)) {
			resetCompressorState();
			left = 0.f;
			right = 0.f;
			return;
		}

		compLastOutputL = inputSampleL;
		compLastOutputR = inputSampleR;
		compFlip = !compFlip;

		left = (float) inputSampleL;
		right = (float) inputSampleR;
	}

	static inline float applyWarmth(float x, float drive) {
		if (drive <= 0.0001f)
			return x;
		float d = clamp(drive, 0.f, 1.f);
		float gain = 1.f + d * 4.f;
		float y = std::tanh(x * gain);
		float makeup = 1.f / std::tanh(gain * 0.5f);
		return y * makeup * 0.5f;
	}

	static inline void readStereoInput(Input& leftIn, Input& rightIn, float& left, float& right) {
		bool l = leftIn.isConnected();
		bool r = rightIn.isConnected();
		if (l && r) {
			left = sanitizef(leftIn.getVoltage(0));
			right = sanitizef(rightIn.getVoltage(0));
		}
		else if (l) {
			left = right = sanitizef(leftIn.getVoltage(0));
		}
		else if (r) {
			left = right = sanitizef(rightIn.getVoltage(0));
		}
		else {
			left = right = 0.f;
		}
	}

	Crossfire() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

		for (int c = 0; c < CHANNELS; c++) {
			int n = c + 1;
			configParam<ChannelCrossfaderQuantity>(chParamId(c, CH_CROSSFADE), 0.f, 1.f, 0.5f, string::f("Channel %d Crossfader", n));
			configParam<GainDbParamQuantity>(chParamId(c, CH_GAIN), -90.f, 90.f, 0.f, string::f("Channel %d Gain", n));
			configSwitch(chParamId(c, CH_MUTE), 0.f, 1.f, 1.f, string::f("Channel %d Mute", n), {"Off", "On"});
			configSwitch(chParamId(c, CH_SOLO), 0.f, 1.f, 0.f, string::f("Channel %d Solo", n), {"Off", "On"});
			configParam<PanParamQuantity>(chParamId(c, CH_PAN), -1.f, 1.f, 0.f, string::f("Channel %d Pan", n));
			configParam<ExpHzQuantity>(chParamId(c, CH_FILTER_CUTOFF), 0.f, 1.f, 1.f, string::f("Channel %d Filter Cutoff", n));
			configSwitch(chParamId(c, CH_XFADE_CV_MODE), 0.f, 2.f, 0.f, string::f("Channel %d Crossfader CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(chParamId(c, CH_XFADE_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("Channel %d Crossfader CV Amount", n), "%", 0.f, 100.f);
			configSwitch(chParamId(c, CH_PAN_CV_MODE), 0.f, 2.f, 0.f, string::f("Channel %d Pan CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(chParamId(c, CH_PAN_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("Channel %d Pan CV Amount", n), "%", 0.f, 100.f);
			configSwitch(chParamId(c, CH_FILTER_CV_MODE), 0.f, 2.f, 0.f, string::f("Channel %d Filter Cutoff CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(chParamId(c, CH_FILTER_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("Channel %d Filter Cutoff CV Amount", n), "%", 0.f, 100.f);
		}

		for (int r = 0; r < RETURNS; r++) {
			int n = r + 1;
			configParam<GainDbParamQuantity>(retParamId(r, RET_LEVEL), -90.f, 90.f, 0.f, string::f("Return %d Level", n));
			configSwitch(retParamId(r, RET_MUTE), 0.f, 1.f, 1.f, string::f("Return %d Mute", n), {"Off", "On"});
		}

		for (int s = 0; s < SLOTS; s++) {
			int n = s + 1;
			configSwitch(fxParamId(s, Crossfire::FX_TYPE), 0.f, 5.f, 0.f, string::f("FX %d Type", n), {"Off", "Stutter", "Reverse", "Delay", "DJ Filter", "Bitcrusher"});
			paramQuantities[fxParamId(s, Crossfire::FX_TYPE)]->snapEnabled = true;
			configParam(fxParamId(s, Crossfire::FX_MIX), 0.f, 1.f, 0.5f, string::f("FX %d Mix", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_STUTTER_DIV), 0.f, 3.f, 2.f, string::f("FX %d Stutter Division", n), {"1/4 beats", "1/8 beats", "1/16 beats", "1/32 beats"});
			paramQuantities[fxParamId(s, Crossfire::FX_STUTTER_DIV)]->snapEnabled = true;
			configParam<BeatsQuantity>(fxParamId(s, Crossfire::FX_STUTTER_LEN), 0.f, 1.f, 0.5f, string::f("FX %d Stutter Length", n));
			configParam(fxParamId(s, Crossfire::FX_STUTTER_AMT), 0.f, 1.f, 1.f, string::f("FX %d Stutter Amount", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_STUTTER_DIV_CV_MODE), 0.f, 2.f, 0.f, string::f("FX %d Stutter Division CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(fxParamId(s, Crossfire::FX_STUTTER_DIV_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("FX %d Stutter Division CV Amount", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_STUTTER_LEN_CV_MODE), 0.f, 2.f, 0.f, string::f("FX %d Stutter Length CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(fxParamId(s, Crossfire::FX_STUTTER_LEN_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("FX %d Stutter Length CV Amount", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_STUTTER_AMT_CV_MODE), 0.f, 2.f, 0.f, string::f("FX %d Stutter Amount CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(fxParamId(s, Crossfire::FX_STUTTER_AMT_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("FX %d Stutter Amount CV Amount", n), "%", 0.f, 100.f);
			configParam<DelayTimeQuantity>(fxParamId(s, Crossfire::FX_DELAY_TIME), 0.f, 1.f, 8.f / 12.f, string::f("FX %d Delay Time", n));
			configParam(fxParamId(s, Crossfire::FX_DELAY_FEEDBACK), 0.f, 0.95f, 0.3f, string::f("FX %d Delay Feedback", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_DELAY_FB_CV_MODE), 0.f, 2.f, 0.f, string::f("FX %d Delay Feedback CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(fxParamId(s, Crossfire::FX_DELAY_FB_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("FX %d Delay Feedback CV Amount", n), "%", 0.f, 100.f);
			auto* fbFilterQ = configParam<ExpHzQuantity>(fxParamId(s, Crossfire::FX_DELAY_FB_FILTER), 0.f, 1.f, 1.f, string::f("FX %d Delay Feedback Filter", n));
			fbFilterQ->expMin = 100.f;
			fbFilterQ->expMax = 20000.f;
			configSwitch(fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_MODE), 0.f, 2.f, 0.f, string::f("FX %d Delay Dry/Wet CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("FX %d Delay Dry/Wet CV Amount", n), "%", 0.f, 100.f);
			configParam(fxParamId(s, Crossfire::FX_BITCRUSHER_AMOUNT), 0.f, 1.f, 0.25f, string::f("FX %d Bitcrusher Amount", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_BITCRUSHER_CV_MODE), 0.f, 2.f, 0.f, string::f("FX %d Bitcrusher Amount CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(fxParamId(s, Crossfire::FX_BITCRUSHER_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("FX %d Bitcrusher Amount CV Amount", n), "%", 0.f, 100.f);
			configSwitch(fxParamId(s, Crossfire::FX_REVERSE_LENGTH), 0.f, 8.f, 6.f, string::f("FX %d Reverse Length", n), {"1/16 beats", "1/8 beats", "1/4 beats", "3/8 beats", "1/2 beats", "3/4 beats", "1 beat", "2 beats", "4 beats"});
			configParam<DJQuantity>(fxParamId(s, Crossfire::FX_DJ_FILTER), -1.f, 1.f, 0.f, string::f("FX %d DJ Filter", n));
		}

		configSwitch(SEL_CHANNEL_PARAM, 0.f, 7.f, 0.f, "Selected Channel", {"Channel 1", "Channel 2", "Channel 3", "Channel 4", "Channel 5", "Channel 6", "Channel 7", "Channel 8"});
		paramQuantities[SEL_CHANNEL_PARAM]->snapEnabled = true;
		configSwitch(SEL_FILTER_TYPE_PARAM, 0.f, 2.f, 0.f, "Selected Channel Filter Type", {"Low-pass", "High-pass", "Band-pass"});
		paramQuantities[SEL_FILTER_TYPE_PARAM]->snapEnabled = true;
		configParam<ExpQQuantity>(SEL_FILTER_RESONANCE_PARAM, 0.f, 1.f, 0.5077f, "Selected Channel Filter Resonance");
		configSwitch(SEL_PHASE_INVERT_PARAM, 0.f, 1.f, 0.f, "Selected Channel Phase Invert", {"Off", "On"});

		configParam(MASTER_COMPRESSOR_PARAM, 0.f, 1.f, 0.f, "Master Compressor", "%", 0.f, 100.f);
		configParam(MASTER_WARMTH_PARAM, 0.f, 1.f, 0.f, "Master Warmth Drive", "%", 0.f, 100.f);
		configParam<GainDbParamQuantity>(MASTER_LEVEL_PARAM, -90.f, 90.f, 0.f, "Master Level");
		configSwitch(MASTER_MUTE_PARAM, 0.f, 1.f, 0.f, "Master Mute", {"Off", "On"});
		configSwitch(MASTER_PROTECTION_PARAM, 0.f, 1.f, 1.f, "Master Output Protection", {"Off", "On"});
		for (int g = 1; g <= GROUP_COUNT; g++) {
			configParam<GainDbParamQuantity>(groupLevelParamId(g), -90.f, 90.f, 0.f, string::f("Group %d Level", g));
			configSwitch(groupMuteParamId(g), 0.f, 1.f, 0.f, string::f("Group %d Mute", g), {"Off", "On"});
			configSwitch(groupSoloParamId(g), 0.f, 1.f, 0.f, string::f("Group %d Solo", g), {"Off", "On"});
		}
		configParam<DJQuantity>(MASTER_DJ_FILTER_PARAM, -1.f, 1.f, 0.f, "Master DJ Filter");
		configSwitch(MASTER_DJ_CV_MODE_PARAM, 0.f, 2.f, 0.f, "Master DJ Filter CV Mode", {"Off", "Attenuator", "Attenuverter"});
		configParam(MASTER_DJ_CV_AMOUNT_PARAM, 0.f, 1.f, 1.f, "Master DJ Filter CV Amount", "%", 0.f, 100.f);
		configParam<MasterXfaderQuantity>(MASTER_CROSSFADER_PARAM, 0.f, 1.f, 1.f, "Master Crossfader");
		configSwitch(TEMPO_CLOCK_DIVISION_PARAM, 0.f, 7.f, 3.f, "Tempo Clock Division", {"Quarter", "8ths", "8th triplet", "16ths", "16th triplet", "32nds", "32nd triplet", "64ths"});
		paramQuantities[TEMPO_CLOCK_DIVISION_PARAM]->snapEnabled = true;

		for (int c = 0; c < CHANNELS; c++) {
			int n = c + 1;
			configInput(chInputId(c, CH_A_IN), string::f("Channel %d A Input", n));
			configInput(chInputId(c, CH_B_IN), string::f("Channel %d B Input", n));
			configInput(chInputId(c, CH_XFADE_CV), string::f("Channel %d Crossfader CV Input", n));
			configInput(chInputId(c, CH_PAN_CV), string::f("Channel %d Pan CV Input", n));
			configInput(chInputId(c, CH_FILTER_CV), string::f("Channel %d Filter Cutoff CV Input", n));
		}
		for (int r = 0; r < RETURNS; r++) {
			int n = r + 1;
			configInput(retInputId(r, RET_LEFT_IN), string::f("Return %d Left/Mono Input", n));
			configInput(retInputId(r, RET_RIGHT_IN), string::f("Return %d Right Input", n));
		}
		configInput(TEMPO_CLOCK_IN, "Tempo Clock Input");
		configInput(MASTER_DJ_FILTER_CV, "Master DJ Filter CV Input");
		for (int s = 0; s < SLOTS; s++) {
			int n = s + 1;
			configInput(fxCvInputId(s, Crossfire::FXCV_STUTTER_DIV), string::f("FX %d Stutter Division CV Input", n));
			configInput(fxCvInputId(s, Crossfire::FXCV_STUTTER_LEN), string::f("FX %d Stutter Length CV Input", n));
			configInput(fxCvInputId(s, Crossfire::FXCV_STUTTER_AMT), string::f("FX %d Stutter Amount CV Input", n));
			configInput(fxCvInputId(s, Crossfire::FXCV_DELAY_DRYWET), string::f("FX %d Delay Dry/Wet CV Input", n));
			configInput(fxCvInputId(s, Crossfire::FXCV_DELAY_FEEDBACK), string::f("FX %d Delay Feedback CV Input", n));
			configInput(fxCvInputId(s, Crossfire::FXCV_BITCRUSHER), string::f("FX %d Bitcrusher Amount CV Input", n));
		}

		configOutput(MASTER_LEFT_OUT, "Master Left Output");
		configOutput(MASTER_RIGHT_OUT, "Master Right Output");
		configOutput(POLY_REC_OUT, "Polyphonic Recording Out");
		refreshChannelPortNames();
		for (int c = 0; c < CHANNELS; c++)
			configOutput(CH1_DIRECT_OUT + c, string::f("Channel %d Direct Output", c + 1));
		initBridge();
		configLight(MASTER_CLIP, "Master Clip Light");

		float qpos = std::log(2.7f / 0.7f) / std::log(10.f / 0.7f);
		for (int c = 0; c < CHANNELS; c++) {
			storedFilterType[c] = 0;
			storedFilterQPos[c] = qpos;
			storedPhaseInvert[c] = false;
			filterLogFreq[c] = std::log(20000.f);
		}
		initDelayBuffers(44100.0);
		lastDelayParam[0] = lastDelayParam[1] = 8.f / 12.f;
		initSmoothedToTargets();

		// Expander message buffers (expander writes producer, we read consumer).
		rightExpander.producerMessage = new CrossfireExpToMainMsg();
		rightExpander.consumerMessage = new CrossfireExpToMainMsg();
	}

	~Crossfire() {
		delete (CrossfireExpToMainMsg*) rightExpander.producerMessage;
		delete (CrossfireExpToMainMsg*) rightExpander.consumerMessage;
	}

	void initDelayBuffers(double sr) {
		if (!(sr > 0.0) || !std::isfinite(sr))
			sr = 44100.0;
		int size = std::max(1, (int) std::ceil(sr * 8.0));
		for (int s = 0; s < SLOTS; s++) {
			delayState[s].bufL.assign((size_t) size, 0.f);
			delayState[s].bufR.assign((size_t) size, 0.f);
			delayState[s].writePos = 0;
			delayState[s].fbL = delayState[s].fbR = 0.f;
		}
	}

	void onSampleRateChange(const SampleRateChangeEvent& e) override {
		initDelayBuffers(e.sampleRate);
		for (int s = 0; s < SLOTS; s++) {
			int t = fxType(s);
			preparedPort[s] = -1;
			pendingPort[s] = (t == FX_STUTTER || t == FX_REVERSE);
		}
		for (int c = 0; c < CHANNELS; c++)
			chFilter[c].reset();
		slotDj[0].reset();
		slotDj[1].reset();
		masterDj.reset();
		// Compressor state retained: its overallscale adapts to sample rate.
	}

	float paramVal(int id) {
		return sanitizef(params[id].getValue());
	}

	int fxType(int s) {
		return clampi((int) std::round(paramVal(fxParamId(s, Crossfire::FX_TYPE))), 0, 5);
	}

	int selectedChannel() {
		return clampi((int) std::round(paramVal(SEL_CHANNEL_PARAM)), 0, CHANNELS - 1);
	}

	static std::string sanitizeChannelName(const std::string& raw) {
		std::string cleaned;
		for (char ch : raw) {
			unsigned char uc = (unsigned char)ch;
			if (uc < 32 || uc == 127)
				continue;
			cleaned.push_back(ch);
		}
		size_t a = 0;
		while (a < cleaned.size() && std::isspace((unsigned char)cleaned[a])) a++;
		size_t b = cleaned.size();
		while (b > a && std::isspace((unsigned char)cleaned[b - 1])) b--;
		cleaned = cleaned.substr(a, b - a);
		if (cleaned.size() > 48) {
			cleaned.resize(48);
			while (!cleaned.empty() && std::isspace((unsigned char)cleaned.back()))
				cleaned.pop_back();
		}
		return cleaned;
	}
	std::string defaultChannelInputName(int c, int kind) {
		int n = c + 1;
		switch (kind) {
			case CH_B_IN: return string::f("Channel %d B Input", n);
			case CH_XFADE_CV: return string::f("Channel %d Crossfader CV Input", n);
			case CH_PAN_CV: return string::f("Channel %d Pan CV Input", n);
			case CH_FILTER_CV: return string::f("Channel %d Filter Cutoff CV Input", n);
			default: return string::f("Channel %d A Input", n);
		}
	}
	std::string defaultChannelOutputName(int c) {
		return string::f("Channel %d Direct Output", c + 1);
	}
	void refreshChannelPortNames() {
		for (int c = 0; c < CHANNELS; c++) {
			std::string suffix = channelNames[c].empty() ? "" : (": " + channelNames[c]);
			for (int k = 0; k < CH_INPUT_COUNT; k++) {
				if (auto* info = getInputInfo(chInputId(c, k)))
					info->name = defaultChannelInputName(c, k) + suffix;
			}
			if (auto* info = getOutputInfo(CH1_DIRECT_OUT + c))
				info->name = defaultChannelOutputName(c) + suffix;
		}
	}
	void initBridge() {
		bridge.init(this, "Crossfire", "Crossfire", "Crossfire");
		bridge.renameKinds = {"channel"};
		bridge.invokeActions = {};
		bridge.onRename = [this](const std::string& kind, int index, const std::string& name, int /*contextIndex*/) -> std::string {
			if (kind != "channel")
				throw std::runtime_error("Unknown rename target.");
			int c = index - 1;
			if (c < 0 || c >= CHANNELS)
				throw std::runtime_error("Channel out of range.");
			std::string n = sanitizeChannelName(name);
			if (n == channelNames[c])
				return n.empty() ? string::f("Channel %d name already cleared.", index) : string::f("Channel %d is already called %s.", index, n.c_str());
			commitChannelRename(c, n);
			bridge.setTarget("channel", index, channelNames[c]);
			return n.empty() ? string::f("Cleared channel %d name.", index) : string::f("Renamed channel %d to %s.", index, n.c_str());
		};
		bridge.onInvoke = [](const std::string& /*action*/) -> std::string {
			throw std::runtime_error("No actions are available for this module.");
		};
		syncBridgeNames();
	}

	void syncBridgeNames() {
		for (int c = 0; c < CHANNELS; c++)
			bridge.setTarget("channel", c + 1, channelNames[c]);
		bridge.writeNames();
	}

	void commitChannelRename(int c, const std::string& raw) {
		if (c < 0 || c >= CHANNELS)
			return;
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		std::string n = sanitizeChannelName(raw);
		if (n == channelNames[c])
			return;
		json_t* oldJ = toJson();
		channelNames[c] = n;
		refreshChannelPortNames();
		bridge.setTarget("channel", c + 1, channelNames[c]);
		bridge.writeNames();
		history::ModuleChange* h = new history::ModuleChange;
		h->name = "rename channel";
		h->moduleId = id;
		h->oldModuleJ = oldJ;
		h->newModuleJ = toJson();
		APP->history->push(h);
	}

	float cvDelta(int inputId, int modeId, int amountId) {
		if (!inputs[inputId].isConnected())
			return 0.f;
		int mode = clampi((int) std::round(paramVal(modeId)), 0, 2);
		if (mode == 0)
			return 0.f;
		float s = clampf(sanitizef(inputs[inputId].getVoltage(0)) / 10.f, -1.f, 1.f);
		float depth = clampf(paramVal(amountId), 0.f, 1.f);
		return mode == 1 ? std::max(s, 0.f) * depth : s * depth;
	}

	float smoothCoeff(const ProcessArgs& args) {
		return clampf(args.sampleTime * 50.f, 0.f, 1.f);
	}

	float globalBpm() {
		// This SDK exposes no public transport BPM; the guard value is used
		// whenever no valid tempo-clock derivation is active (locked rule).
		return 120.f;
	}

	double effectiveBpm() {
		if (tempoSource.validNow(time))
			return tempoSource.heldBpm;
		return globalBpm();
	}

	void updateTempoSource(bool edge) {
		if (!edge)
			return;
		if (tempoSource.hasEdge) {
			double interval = time - tempoSource.lastEdgeTime;
			if (interval > 0.0) {
				static const double ppb[8] = {1, 2, 3, 4, 6, 8, 12, 16};
				int div = clampi((int) std::round(paramVal(TEMPO_CLOCK_DIVISION_PARAM)), 0, 7);
				if (tempoSource.lastInterval > 0.0 && interval > 2.0 * tempoSource.lastInterval) {
					tempoSource.valid = false;
					tempoSource.lastInterval = 0.0;
				}
				else {
					tempoSource.lastInterval = interval;
					tempoSource.heldBpm = clampf((float) (60.0 / (interval * ppb[div])), 30.f, 300.f);
					tempoSource.valid = true;
				}
			}
		}
		tempoSource.lastEdgeTime = time;
		tempoSource.hasEdge = true;
	}

	void recomputeTempoFromDivision() {
		if (tempoSource.lastInterval > 0.0 && tempoSource.valid) {
			static const double ppb[8] = {1, 2, 3, 4, 6, 8, 12, 16};
			int div = clampi((int) std::round(paramVal(TEMPO_CLOCK_DIVISION_PARAM)), 0, 7);
			tempoSource.heldBpm = clampf((float) (60.0 / (tempoSource.lastInterval * ppb[div])), 30.f, 300.f);
		}
	}

	float curveGain(float d) {
		float dd = clampf(d, 0.f, 1.f);
		if (curve == 1)
			return std::sqrt(dd);
		if (curve == 2) {
			float t = clampf(dd / 0.25f, 0.f, 1.f);
			return t * t * (3.f - 2.f * t);
		}
		return dd;
	}

	void panGains(float p, float& Lg, float& Rg) {
		float pp = clampf(p, -1.f, 1.f);
		if (panLaw == 1) {
			float th = (pp + 1.f) * 3.14159265358979323846f * 0.25f;
			Lg = std::cos(th);
			Rg = std::sin(th);
		}
		else if (panLaw == 2) {
			float th = (pp + 1.f) * 3.14159265358979323846f * 0.25f;
			float c = std::cos(th), s = std::sin(th);
			Lg = c * c;
			Rg = s * s;
		}
		else {
			if (pp < 0.f) { Lg = 1.f; Rg = 1.f + pp; }
			else { Lg = 1.f - pp; Rg = 1.f; }
		}
	}

	float expHzFromPos(float pos, float lo, float hi) {
		float t = clampf(pos, 0.f, 1.f);
		return lo * std::pow(hi / lo, t);
	}

	float expQFromPos(float pos) {
		return 0.7f * std::pow(10.f / 0.7f, clampf(pos, 0.f, 1.f));
	}

	void syncSelectedChannel() {
		int sel = selectedChannel();
		if (sel != lastSelected) {
			params[SEL_FILTER_TYPE_PARAM].setValue((float) storedFilterType[sel]);
			params[SEL_FILTER_RESONANCE_PARAM].setValue(storedFilterQPos[sel]);
			params[SEL_PHASE_INVERT_PARAM].setValue(storedPhaseInvert[sel] ? 1.f : 0.f);
			lastSelType = storedFilterType[sel];
			lastSelQ = storedFilterQPos[sel];
			lastSelPhase = storedPhaseInvert[sel] ? 1 : 0;
			lastSelected = sel;
			return;
		}
		int t = clampi((int) std::round(paramVal(SEL_FILTER_TYPE_PARAM)), 0, 2);
		float q = clampf(paramVal(SEL_FILTER_RESONANCE_PARAM), 0.f, 1.f);
		int ph = paramVal(SEL_PHASE_INVERT_PARAM) > 0.5f ? 1 : 0;
		if (t != lastSelType) { storedFilterType[sel] = t; lastSelType = t; }
		if (q != lastSelQ) { storedFilterQPos[sel] = q; lastSelQ = q; }
		if (ph != lastSelPhase) { storedPhaseInvert[sel] = ph != 0; lastSelPhase = ph; }
	}

	float delayFreeMsFromPos(float pos) {
		return std::exp(clampf(pos, 0.f, 1.f) * std::log(2000.f));
	}
	float delayPosFromFreeMs(float ms) {
		return clampf(std::log(clampf(ms, 1.f, 2000.f)) / std::log(2000.f), 0.f, 1.f);
	}

	void writeDelayStoreFromParam(int s) {
		float pos = clampf(paramVal(fxParamId(s, Crossfire::FX_DELAY_TIME)), 0.f, 1.f);
		if (delayMode[s] == 0)
			storedSyncedStep[s] = clampi((int) std::round(pos * 12.f), 0, 12);
		else
			storedFreeMs[s] = delayFreeMsFromPos(pos);
		lastDelayParam[s] = pos;
	}

	void setDelayParamFromStore(int s) {
		float pos = (delayMode[s] == 0)
			? (float) storedSyncedStep[s] / 12.f
			: delayPosFromFreeMs(storedFreeMs[s]);
		params[fxParamId(s, Crossfire::FX_DELAY_TIME)].setValue(pos);
		lastDelayParam[s] = pos;
	}

	void syncDelayStores() {
		for (int s = 0; s < SLOTS; s++) {
			float pos = clampf(paramVal(fxParamId(s, Crossfire::FX_DELAY_TIME)), 0.f, 1.f);
			if (pos != lastDelayParam[s])
				writeDelayStoreFromParam(s);
		}
	}

	void setDelayMode(int s, int mode) {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		if (delayMode[s] == mode)
			return;
		writeDelayStoreFromParam(s);
		delayMode[s] = mode;
		setDelayParamFromStore(s);
	}

	void resetSlotEffect(int s) {
		delayState[s].clear();
		bitcrush[s].reset();
		slotDj[s].reset();
		portFx[s].reset();
		preparedPort[s] = -1;
		int t = fxType(s);
		pendingPort[s] = (t == FX_STUTTER || t == FX_REVERSE);
	}

	void clearTransients(bool fxOnly) {
		if (!fxOnly) {
			for (int c = 0; c < CHANNELS; c++)
				chFilter[c].reset();
			masterDj.reset();
			resetCompressorState();
		}
		for (int s = 0; s < SLOTS; s++) {
			delayState[s].clear();
			bitcrush[s].reset();
			slotDj[s].reset();
			portFx[s].reset();
			preparedPort[s] = -1;
			int t = fxType(s);
			pendingPort[s] = (t == FX_STUTTER || t == FX_REVERSE);
		}
	}

	void processDj(DjState& st, float& ioL, float& ioR, float targetPos, float smooth, double sr) {
		float pos = centreSnap(clampf(targetPos, -1.f, 1.f), 0.f);
		float logMin = std::log(20.f);
		float logMax = std::log(20000.f);
		float targetLogFreq = (pos > 0.f) ? (logMin + pos * (logMax - logMin)) : (logMax + pos * (logMax - logMin));
		float freq = std::exp(targetLogFreq);
		st.smoothLogFreq += (std::log(freq) - st.smoothLogFreq) * smooth;
		float f = std::exp(st.smoothLogFreq);
		float q = 0.707f;
		ChannelFilterCoeffs c = makeCoeffs(f, q, pos > 0.f ? 1 : 0, sr);
		float oL = st.L.process(ioL, c.b0, c.b1, c.b2, c.a1, c.a2);
		float oR = st.R.process(ioR, c.b0, c.b1, c.b2, c.a1, c.a2);
		if (pos == 0.f)
			return; // output dry at exact centre; state above still advanced
		ioL = oL;
		ioR = oR;
	}

	float readInterp(const std::vector<float>& buf, int writePos, float delaySamples) {
		int size = (int) buf.size();
		if (size <= 1)
			return 0.f;
		float d = std::isfinite(delaySamples) ? clampf(delaySamples, 0.f, (float) (size - 1)) : 0.f;
		float rp = (float) writePos - d;
		while (rp < 0.f) rp += (float) size;
		while (rp >= (float) size) rp -= (float) size;
		int i0 = (int) std::floor(rp);
		int i1 = (i0 + 1) % size;
		float frac = rp - (float) i0;
		return buf[(size_t) i0] * (1.f - frac) + buf[(size_t) i1] * frac;
	}

	void processDelaySlot(int s, float inL, float inR, float& outL, float& outR, double effBpm, double sr) {
		DelayState& d = delayState[s];
		if (d.bufL.empty()) {
			outL = inL;
			outR = inR;
			return;
		}
		float delaySamples;
		if (delayMode[s] == 0) {
			float beats = SYNCED_BEATS[clampi(storedSyncedStep[s], 0, 12)];
			delaySamples = (float) (beats * (60.0 / std::max(1.0, effBpm)) * sr);
		}
		else {
			delaySamples = storedFreeMs[s] * 0.001f * (float) sr;
		}
		float fbAmt = clampf(paramVal(fxParamId(s, Crossfire::FX_DELAY_FEEDBACK)) + cvDelta(fxCvInputId(s, Crossfire::FXCV_DELAY_FEEDBACK), fxParamId(s, Crossfire::FX_DELAY_FB_CV_MODE), fxParamId(s, Crossfire::FX_DELAY_FB_CV_AMOUNT)), 0.f, 0.95f);
		float fbFreq = expHzFromPos(paramVal(fxParamId(s, Crossfire::FX_DELAY_FB_FILTER)), 100.f, 20000.f);
		float coeff = 1.f - std::exp(-2.f * 3.141592653589793f * fbFreq / (float) sr);
		float wetL = readInterp(d.bufL, d.writePos, delaySamples);
		float wetR = readInterp(d.bufR, d.writePos, delaySamples);
		d.fbL += coeff * (wetL - d.fbL);
		d.fbR += coeff * (wetR - d.fbR);
		d.bufL[(size_t) d.writePos] = inL + d.fbL * fbAmt;
		d.bufR[(size_t) d.writePos] = inR + d.fbR * fbAmt;
		d.writePos = (d.writePos + 1) % (int) d.bufL.size();
		outL = wetL;
		outR = wetR;
	}

	void processBitcrushSlot(int s, float inL, float inR, float& outL, float& outR) {
		float amt = clampf(paramVal(fxParamId(s, Crossfire::FX_BITCRUSHER_AMOUNT)) + cvDelta(fxCvInputId(s, Crossfire::FXCV_BITCRUSHER), fxParamId(s, Crossfire::FX_BITCRUSHER_CV_MODE), fxParamId(s, Crossfire::FX_BITCRUSHER_CV_AMOUNT)), 0.f, 1.f);
		int bits = clampi((int) std::round(16.f - 15.f * amt), 1, 16);
		int div = 1 << clampi((int) std::round(amt * 5.f), 0, 5);
		float levels = std::pow(2.f, (float) (bits - 1));
		auto quantize = [&](float x) {
			float y = clampf(x / 10.f, -1.f, 1.f);
			return std::round(y * levels) / levels * 10.f;
		};
		BitcrushState& b = bitcrush[s];
		b.phaseL += 1.f;
		if (b.phaseL >= (float) div) { b.phaseL -= (float) div; b.heldL = quantize(inL); }
		b.phaseR += 1.f;
		if (b.phaseR >= (float) div) { b.phaseR -= (float) div; b.heldR = quantize(inR); }
		outL = b.heldL;
		outR = b.heldR;
	}

	void processPortPrepares() {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		double sr = (APP && APP->engine) ? APP->engine->getSampleRate() : 44100.0;
		for (int s = 0; s < SLOTS; s++) {
			if (!pendingPort[s])
				continue;
			int t = fxType(s);
			if (t == FX_STUTTER || t == FX_REVERSE) {
				int desired = (t == FX_STUTTER) ? efxrack::FX_Stutter : efxrack::FX_Reverse;
				portFx[s].prepare(desired, sr);
				preparedPort[s] = desired;
			}
			pendingPort[s] = false;
		}
	}

	void processSlot(int s, float inL, float inR, float& outL, float& outR, double effBpm, float smooth, double sr) {
		int type = fxType(s);
		if (type != prevFxType[s]) {
			resetSlotEffect(s);
			prevFxType[s] = type;
		}
		float wetL = inL, wetR = inR;
		if (type == FX_STUTTER || type == FX_REVERSE) {
			int desired = (type == FX_STUTTER) ? efxrack::FX_Stutter : efxrack::FX_Reverse;
			if (preparedPort[s] != desired) {
				pendingPort[s] = true; // slot passes dry until prepared on the UI thread
			}
			else {
				portFx[s].setTempo(effBpm);
				float e1, e2, e3;
				if (type == FX_STUTTER) {
					float divPos = clampf(paramVal(fxParamId(s, Crossfire::FX_STUTTER_DIV)) / 3.f
						+ cvDelta(fxCvInputId(s, Crossfire::FXCV_STUTTER_DIV), fxParamId(s, Crossfire::FX_STUTTER_DIV_CV_MODE), fxParamId(s, Crossfire::FX_STUTTER_DIV_CV_AMOUNT)), 0.f, 1.f);
					e1 = divPos;
					e2 = clampf(paramVal(fxParamId(s, Crossfire::FX_STUTTER_LEN)) + cvDelta(fxCvInputId(s, Crossfire::FXCV_STUTTER_LEN), fxParamId(s, Crossfire::FX_STUTTER_LEN_CV_MODE), fxParamId(s, Crossfire::FX_STUTTER_LEN_CV_AMOUNT)), 0.f, 1.f);
					e3 = clampf(paramVal(fxParamId(s, Crossfire::FX_STUTTER_AMT)) + cvDelta(fxCvInputId(s, Crossfire::FXCV_STUTTER_AMT), fxParamId(s, Crossfire::FX_STUTTER_AMT_CV_MODE), fxParamId(s, Crossfire::FX_STUTTER_AMT_CV_AMOUNT)), 0.f, 1.f);
				}
				else {
					e1 = clampf(paramVal(fxParamId(s, Crossfire::FX_REVERSE_LENGTH)) / 8.f, 0.f, 1.f);
					e2 = reverseType[s] ? 1.f : 0.f;
					e3 = 0.5f;
				}
				portFx[s].setParams(desired, e1, e2, e3);
				portFx[s].processSample(inL, inR, wetL, wetR);
			}
		}
		else if (type == FX_DELAY) {
			processDelaySlot(s, inL, inR, wetL, wetR, effBpm, sr);
		}
		else if (type == FX_BITCRUSH) {
			processBitcrushSlot(s, inL, inR, wetL, wetR);
		}
		else if (type == FX_DJ) {
			wetL = inL;
			wetR = inR;
			processDj(slotDj[s], wetL, wetR, paramVal(fxParamId(s, Crossfire::FX_DJ_FILTER)), smooth, sr);
		}
		float mixTarget = clampf(paramVal(fxParamId(s, Crossfire::FX_MIX)), 0.f, 1.f);
		if (type == FX_DELAY)
			mixTarget = clampf(mixTarget + cvDelta(fxCvInputId(s, Crossfire::FXCV_DELAY_DRYWET), fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_MODE), fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_AMOUNT)), 0.f, 1.f);
		mixSmooth[s] += (mixTarget - mixSmooth[s]) * smooth;
		float m = mixSmooth[s];
		outL = inL * (1.f - m) + wetL * m;
		outR = inR * (1.f - m) + wetR * m;
	}

	static int groupLevelParamId(int g) { return GROUP1_LEVEL_PARAM + (g - 1) * 3; }
	static int groupMuteParamId(int g) { return GROUP1_LEVEL_PARAM + (g - 1) * 3 + 1; }
	static int groupSoloParamId(int g) { return GROUP1_LEVEL_PARAM + (g - 1) * 3 + 2; }
	float groupLevelGain(int g) {
		if (g < 1 || g > GROUP_COUNT)
			return 1.f;
		float db = sanitizef(params[groupLevelParamId(g)].getValue());
		return (db <= -90.f) ? 0.f : std::pow(10.f, db / 20.f);
	}
	bool groupIsMuted(int g) {
		return g >= 1 && g <= GROUP_COUNT && params[groupMuteParamId(g)].getValue() > 0.5f;
	}
	bool groupIsSolo(int g) {
		return g >= 1 && g <= GROUP_COUNT && params[groupSoloParamId(g)].getValue() > 0.5f;
	}
	int groupMemberCount(int g) {
		int n = 0;
		for (int c = 0; c < 16; c++)
			if (groupAssign[c] == g)
				n++;
		return n;
	}
	bool anyGroupSoloActive() {
		for (int g = 1; g <= GROUP_COUNT; g++)
			if (groupIsSolo(g) && groupMemberCount(g) > 0)
				return true;
		return false;
	}

	float channelGainTarget(int c, bool anySolo) {
		bool muted = paramVal(chParamId(c, CH_MUTE)) > 0.5f;
		bool soloed = paramVal(chParamId(c, CH_SOLO)) > 0.5f;
		int grp = groupAssign[c];
		bool grpMuted = grp > 0 && groupIsMuted(grp);
		bool grpSolo = grp > 0 && groupIsSolo(grp);
		bool active = !muted && !grpMuted && (!anySolo || soloed || grpSolo);
		return active ? dbToLinear(paramVal(chParamId(c, CH_GAIN))) * (grp > 0 ? groupLevelGain(grp) : 1.f) : 0.f;
	}

	void initSmoothedToTargets() {
		bool anySolo = anyGroupSoloActive();
		for (int c = 0; c < CHANNELS; c++)
			if (paramVal(chParamId(c, CH_SOLO)) > 0.5f)
				anySolo = true;
		for (int c = 0; c < CHANNELS; c++) {
			xfadeSmooth[c] = centreSnap(clampf(paramVal(chParamId(c, CH_CROSSFADE)) + cvDelta(chInputId(c, CH_XFADE_CV), chParamId(c, CH_XFADE_CV_MODE), chParamId(c, CH_XFADE_CV_AMOUNT)), 0.f, 1.f), 0.5f);
			gainSmooth[c] = channelGainTarget(c, anySolo);
			panSmooth[c] = centreSnap(clampf(paramVal(chParamId(c, CH_PAN)) + cvDelta(chInputId(c, CH_PAN_CV), chParamId(c, CH_PAN_CV_MODE), chParamId(c, CH_PAN_CV_AMOUNT)), -1.f, 1.f), 0.f);
			float cpos = clampf(paramVal(chParamId(c, CH_FILTER_CUTOFF)) + cvDelta(chInputId(c, CH_FILTER_CV), chParamId(c, CH_FILTER_CV_MODE), chParamId(c, CH_FILTER_CV_AMOUNT)), 0.f, 1.f);
			filterLogFreq[c] = std::log(expHzFromPos(cpos, 20.f, 20000.f));
		}
		for (int r = 0; r < RETURNS; r++) {
			bool muted = paramVal(retParamId(r, RET_MUTE)) > 0.5f;
			returnGainSmooth[r] = muted ? 0.f : dbToLinear(paramVal(retParamId(r, RET_LEVEL)));
		}
		bool masterMuted = paramVal(MASTER_MUTE_PARAM) > 0.5f;
		masterGainSmooth = masterMuted ? 0.f : dbToLinear(paramVal(MASTER_LEVEL_PARAM));
		xfSmooth = clampf(paramVal(MASTER_CROSSFADER_PARAM), 0.f, 1.f);
		for (int s = 0; s < SLOTS; s++) {
			float mt = clampf(paramVal(fxParamId(s, Crossfire::FX_MIX)), 0.f, 1.f);
			if (fxType(s) == FX_DELAY)
				mt = clampf(mt + cvDelta(fxCvInputId(s, Crossfire::FXCV_DELAY_DRYWET), fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_MODE), fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_AMOUNT)), 0.f, 1.f);
			mixSmooth[s] = mt;
		}
	}

	void process(const ProcessArgs& args) override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		time += (double) args.sampleTime;
		float smooth = smoothCoeff(args);
		double sr = args.sampleRate > 0.0 ? args.sampleRate : 44100.0;

		syncSelectedChannel();
		syncDelayStores();

		bool tempoConnected = inputs[TEMPO_CLOCK_IN].isConnected();
		bool tempoEdge = tempoTrigger.process(tempoConnected ? sanitizef(inputs[TEMPO_CLOCK_IN].getVoltage(0)) : 0.f);
		if (!tempoConnected)
			tempoSource.clear();
		else
			updateTempoSource(tempoEdge);
		int divNow = clampi((int) std::round(paramVal(TEMPO_CLOCK_DIVISION_PARAM)), 0, 7);
		if (divNow != lastTempoDivision) {
			if (lastTempoDivision >= 0 && tempoSource.validNow(time))
				recomputeTempoFromDivision();
			lastTempoDivision = divNow;
		}
		double effBpm = effectiveBpm();

		bool anySolo = false;
		for (int c = 0; c < CHANNELS; c++)
			if (paramVal(chParamId(c, CH_SOLO)) > 0.5f)
				anySolo = true;
		bool ownAnySolo = anySolo;
		bool groupAnySolo = anyGroupSoloActive();
		anySolo = anySolo || groupAnySolo;

		// Linked expander (channels 9-16), if present on the right.
		Module* expModule = rightExpander.module;
		bool expanderLinked = expModule && expModule->model == modelCrossfireExpander;
		CrossfireExpToMainMsg* expMsg = expanderLinked ? (CrossfireExpToMainMsg*) rightExpander.consumerMessage : nullptr;
		if (expMsg && expMsg->anySolo)
			anySolo = true;

		float masterL = 0.f, masterR = 0.f;
		float stems[CHANNELS] = {};
		for (int c = 0; c < CHANNELS; c++) {
			float aIn = sanitizef(inputs[chInputId(c, CH_A_IN)].getVoltage(0));
			float bIn = sanitizef(inputs[chInputId(c, CH_B_IN)].getVoltage(0));
			float xTarget = centreSnap(clampf(paramVal(chParamId(c, CH_CROSSFADE)) + cvDelta(chInputId(c, CH_XFADE_CV), chParamId(c, CH_XFADE_CV_MODE), chParamId(c, CH_XFADE_CV_AMOUNT)), 0.f, 1.f), 0.5f);
			xfadeSmooth[c] += (xTarget - xfadeSmooth[c]) * smooth;
			float d = std::fabs(xfadeSmooth[c] - 0.5f) * 2.f;
			float cg = curveGain(d);
			float mono = xfadeSmooth[c] < 0.5f ? aIn * cg : (xfadeSmooth[c] > 0.5f ? bIn * cg : 0.f);

			float gTarget = channelGainTarget(c, anySolo);
			gainSmooth[c] += (gTarget - gainSmooth[c]) * smooth;
			mono *= gainSmooth[c];
			if (storedPhaseInvert[c])
				mono = -mono;

			if (signalMode == 0) {
				float cpos = clampf(paramVal(chParamId(c, CH_FILTER_CUTOFF)) + cvDelta(chInputId(c, CH_FILTER_CV), chParamId(c, CH_FILTER_CV_MODE), chParamId(c, CH_FILTER_CV_AMOUNT)), 0.f, 1.f);
				float freq = expHzFromPos(cpos, 20.f, 20000.f);
				filterLogFreq[c] += (std::log(freq) - filterLogFreq[c]) * smooth;
				float f = std::exp(filterLogFreq[c]);
				float q = expQFromPos(storedFilterQPos[c]);
				ChannelFilterCoeffs cf = makeCoeffs(f, q, storedFilterType[c], sr);
				mono = chFilter[c].process(mono, cf.b0, cf.b1, cf.b2, cf.a1, cf.a2);
				if (storedFilterType[c] == 2 && q > 0.f)
					mono /= q;
			}
			stems[c] = mono;

			float pTarget = centreSnap(clampf(paramVal(chParamId(c, CH_PAN)) + cvDelta(chInputId(c, CH_PAN_CV), chParamId(c, CH_PAN_CV_MODE), chParamId(c, CH_PAN_CV_AMOUNT)), -1.f, 1.f), 0.f);
			panSmooth[c] += (pTarget - panSmooth[c]) * smooth;
			float gl, gr;
			panGains(panSmooth[c], gl, gr);
			float stL = mono * gl;
			float stR = mono * gr;
			outputs[CH1_DIRECT_OUT + c].setVoltage(sanitizef((stL + stR) * 0.5f));
			masterL += stL;
			masterR += stR;
		}

		// Expander channels (9-16) into the master bus, before returns/FX.
		if (expMsg) {
			for (int c = 0; c < CHANNELS; c++) {
				masterL += sanitizef(expMsg->mixL[c]);
				masterR += sanitizef(expMsg->mixR[c]);
			}
		}

		float returnMono[RETURNS] = {};
		for (int r = 0; r < RETURNS; r++) {
			float lIn = 0.f, rIn = 0.f;
			readStereoInput(inputs[retInputId(r, RET_LEFT_IN)], inputs[retInputId(r, RET_RIGHT_IN)], lIn, rIn);
			bool muted = paramVal(retParamId(r, RET_MUTE)) > 0.5f;
			float target = muted ? 0.f : dbToLinear(paramVal(retParamId(r, RET_LEVEL)));
			returnGainSmooth[r] += (target - returnGainSmooth[r]) * smooth;
			float g = returnGainSmooth[r];
			masterL += lIn * g;
			masterR += rIn * g;
			returnMono[r] = (lIn + rIn) * 0.5f * g;
		}

		float dryTapL = masterL, dryTapR = masterR;
		float fx1L = 0.f, fx1R = 0.f, fx2L = 0.f, fx2R = 0.f;
		processSlot(0, masterL, masterR, fx1L, fx1R, effBpm, smooth, sr);
		processSlot(1, fx1L, fx1R, fx2L, fx2R, effBpm, smooth, sr);

		xfSmooth += (clampf(paramVal(MASTER_CROSSFADER_PARAM), 0.f, 1.f) - xfSmooth) * smooth;
		float xfL, xfR;
		float ang = xfSmooth * 3.14159265358979323846f * 0.5f;
		float cs = std::cos(ang), sn = std::sin(ang);
		if (masterXfaderMode == 1) {
			xfL = fx1L * cs + fx2L * sn;
			xfR = fx1R * cs + fx2R * sn;
		}
		else {
			xfL = dryTapL * cs + fx2L * sn;
			xfR = dryTapR * cs + fx2R * sn;
		}
		float wetFold = (fx2L + fx2R) * 0.5f;
		float xfFold = (xfL + xfR) * 0.5f;

		float sigL = xfL, sigR = xfR;
		if (signalMode == 0) {
			float compAmt = paramVal(MASTER_COMPRESSOR_PARAM);
			if (compAmt > 0.0001f) {
				sigL *= 0.2f;
				sigR *= 0.2f;
				processMasterCompressor(sigL, sigR, compAmt, (float) sr);
				sigL *= 5.f;
				sigR *= 5.f;
			}
			float warmth = paramVal(MASTER_WARMTH_PARAM);
			if (warmth > 0.0001f) {
				sigL = applyWarmth(sigL / 5.f, warmth) * 5.f;
				sigR = applyWarmth(sigR / 5.f, warmth) * 5.f;
			}
			float djPos = centreSnap(clampf(paramVal(MASTER_DJ_FILTER_PARAM) + cvDelta(MASTER_DJ_FILTER_CV, MASTER_DJ_CV_MODE_PARAM, MASTER_DJ_CV_AMOUNT_PARAM), -1.f, 1.f), 0.f);
			processDj(masterDj, sigL, sigR, djPos, smooth, sr);
		}

		bool masterMuted = paramVal(MASTER_MUTE_PARAM) > 0.5f;
		float masterTarget = masterMuted ? 0.f : dbToLinear(paramVal(MASTER_LEVEL_PARAM));
		masterGainSmooth += (masterTarget - masterGainSmooth) * smooth;
		sigL *= masterGainSmooth;
		sigR *= masterGainSmooth;

		if (signalMode == 0 && paramVal(MASTER_PROTECTION_PARAM) > 0.5f) {
			sigL = 10.f * std::tanh(sigL / 10.f);
			sigR = 10.f * std::tanh(sigR / 10.f);
		}
		sigL = sanitizef(sigL);
		sigR = sanitizef(sigR);
		outputs[MASTER_LEFT_OUT].setVoltage(sigL);
		outputs[MASTER_RIGHT_OUT].setVoltage(sigR);
		lights[MASTER_CLIP].setBrightness(signalMode == 0 && (std::fabs(sigL) >= 9.5f || std::fabs(sigR) >= 9.5f) ? 1.f : 0.f);

		int polyCh = 0;
		auto setPoly = [&](float v) {
			if (polyCh < 16)
				outputs[POLY_REC_OUT].setVoltage(sanitizef(v), polyCh);
			polyCh++;
		};
		switch (recordingMode) {
			case 1:
				setPoly(sigL);
				setPoly(sigR);
				break;
			case 2:
				for (int c = 0; c < CHANNELS; c++) setPoly(stems[c]);
				if (expMsg) for (int c = 0; c < CHANNELS; c++) setPoly(expMsg->stem[c]);
				break;
			case 3:
				for (int r = 0; r < RETURNS; r++) setPoly(returnMono[r]);
				break;
			case 4:
				setPoly(sigL);
				setPoly(sigR);
				for (int c = 0; c < CHANNELS; c++) setPoly(stems[c]);
				if (expMsg) for (int c = 0; c < CHANNELS; c++) setPoly(expMsg->stem[c]);
				for (int r = 0; r < RETURNS; r++) setPoly(returnMono[r]);
				break;
			case 5:
				setPoly(sigL);
				setPoly(sigR);
				for (int c = 0; c < CHANNELS; c++) setPoly(stems[c]);
				if (expMsg) for (int c = 0; c < CHANNELS; c++) setPoly(expMsg->stem[c]);
				for (int r = 0; r < RETURNS; r++) setPoly(returnMono[r]);
				setPoly(wetFold);
				setPoly(xfFold);
				break;
			default:
				break;
		}
		outputs[POLY_REC_OUT].setChannels(recordingMode == 0 ? 0 : polyCh);

		// Report solo state and global context to the expander (one-sample delay).
		if (expanderLinked) {
			auto* outMsg = (CrossfireMainToExpMsg*) expModule->getLeftExpander().producerMessage;
			if (outMsg) {
				outMsg->anySolo = ownAnySolo || groupAnySolo;
				outMsg->curve = curve;
				outMsg->panLaw = panLaw;
				outMsg->signalMode = signalMode;
				for (int ec = 0; ec < CHANNELS; ec++) {
					int g = groupAssign[CHANNELS + ec];
					outMsg->groupGain[ec] = (g > 0) ? groupLevelGain(g) : 1.f;
					outMsg->groupMuted[ec] = (g > 0) && groupIsMuted(g);
					outMsg->groupSolo[ec] = (g > 0) && groupIsSolo(g);
				}
				expModule->getLeftExpander().requestMessageFlip();
			}
		}
	}

	// ---- Clipboards ----
	struct ChannelClipboard {
		bool has = false;
		float crossfader = 0.5f, gainDb = 0.f, pan = 0.f, cutoffPos = 1.f;
		bool mute = true, solo = false;
		int filterType = 0;
		float filterQPos = 0.5077f;
		bool phase = false;
		int cvModes[3] = {0, 0, 0};
		float cvAmounts[3] = {1.f, 1.f, 1.f};
	};
	ChannelClipboard channelClipboard;

	struct EffectsClipboard {
		bool has = false;
		float fxParams[SLOTS * FX_PARAM_COUNT] = {};
		int delayModes[SLOTS] = {0, 0};
		int reverseTypes[SLOTS] = {0, 0};
		float freeMs[SLOTS] = {375.f, 375.f};
		int syncedSteps[SLOTS] = {8, 8};
	};
	EffectsClipboard effectsClipboard;

	constexpr float defaultQPos() const {
		return 0.5077f;
	}

	ChannelClipboard snapshotChannel(int c) {
		syncSelectedChannel();
		ChannelClipboard s;
		s.has = true;
		s.crossfader = paramVal(chParamId(c, CH_CROSSFADE));
		s.gainDb = paramVal(chParamId(c, CH_GAIN));
		s.mute = paramVal(chParamId(c, CH_MUTE)) > 0.5f;
		s.solo = paramVal(chParamId(c, CH_SOLO)) > 0.5f;
		s.pan = paramVal(chParamId(c, CH_PAN));
		s.cutoffPos = paramVal(chParamId(c, CH_FILTER_CUTOFF));
		s.filterType = storedFilterType[c];
		s.filterQPos = storedFilterQPos[c];
		s.phase = storedPhaseInvert[c];
		s.cvModes[0] = clampi((int) std::round(paramVal(chParamId(c, CH_XFADE_CV_MODE))), 0, 2);
		s.cvModes[1] = clampi((int) std::round(paramVal(chParamId(c, CH_PAN_CV_MODE))), 0, 2);
		s.cvModes[2] = clampi((int) std::round(paramVal(chParamId(c, CH_FILTER_CV_MODE))), 0, 2);
		s.cvAmounts[0] = paramVal(chParamId(c, CH_XFADE_CV_AMOUNT));
		s.cvAmounts[1] = paramVal(chParamId(c, CH_PAN_CV_AMOUNT));
		s.cvAmounts[2] = paramVal(chParamId(c, CH_FILTER_CV_AMOUNT));
		return s;
	}

	void applyChannelClipboard(int c, const ChannelClipboard& s) {
		params[chParamId(c, CH_CROSSFADE)].setValue(s.crossfader);
		params[chParamId(c, CH_GAIN)].setValue(s.gainDb);
		params[chParamId(c, CH_MUTE)].setValue(s.mute ? 1.f : 0.f);
		params[chParamId(c, CH_SOLO)].setValue(s.solo ? 1.f : 0.f);
		params[chParamId(c, CH_PAN)].setValue(s.pan);
		params[chParamId(c, CH_FILTER_CUTOFF)].setValue(s.cutoffPos);
		params[chParamId(c, CH_XFADE_CV_MODE)].setValue((float) s.cvModes[0]);
		params[chParamId(c, CH_XFADE_CV_AMOUNT)].setValue(s.cvAmounts[0]);
		params[chParamId(c, CH_PAN_CV_MODE)].setValue((float) s.cvModes[1]);
		params[chParamId(c, CH_PAN_CV_AMOUNT)].setValue(s.cvAmounts[1]);
		params[chParamId(c, CH_FILTER_CV_MODE)].setValue((float) s.cvModes[2]);
		params[chParamId(c, CH_FILTER_CV_AMOUNT)].setValue(s.cvAmounts[2]);
		storedFilterType[c] = s.filterType;
		storedFilterQPos[c] = s.filterQPos;
		storedPhaseInvert[c] = s.phase;
		if (c == selectedChannel()) {
			params[SEL_FILTER_TYPE_PARAM].setValue((float) s.filterType);
			params[SEL_FILTER_RESONANCE_PARAM].setValue(s.filterQPos);
			params[SEL_PHASE_INVERT_PARAM].setValue(s.phase ? 1.f : 0.f);
			lastSelType = s.filterType;
			lastSelQ = s.filterQPos;
			lastSelPhase = s.phase ? 1 : 0;
			lastSelected = c;
		}
	}

	void setSignalMode(int mode) {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		int m = clampi(mode, 0, 1);
		if (signalMode == m)
			return;
		signalMode = m;
		for (int c = 0; c < CHANNELS; c++)
			chFilter[c].reset();
		masterDj.reset();
		resetCompressorState();
	}

	void resetAllDefaults() {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		Module::onReset();
		signalMode = 0;
		curve = 0;
		panLaw = 0;
		recordingMode = 1;
		masterXfaderMode = 0;
		for (int c = 0; c < CHANNELS; c++) {
			storedFilterType[c] = 0;
			storedFilterQPos[c] = defaultQPos();
			storedPhaseInvert[c] = false;
			channelNames[c].clear();
		}
		for (int c = 0; c < 16; c++)
			groupAssign[c] = 0;
		refreshChannelPortNames();
		syncBridgeNames();
		for (int s = 0; s < SLOTS; s++) {
			delayMode[s] = 0;
			reverseType[s] = 0;
			storedFreeMs[s] = 375.f;
			storedSyncedStep[s] = 8;
			setDelayParamFromStore(s);
			prevFxType[s] = 0;
			preparedPort[s] = -1;
			pendingPort[s] = false;
		}
		tempoSource.clear();
		tempoTrigger.reset();
		lastTempoDivision = -1;
		channelClipboard.has = false;
		effectsClipboard.has = false;
		clearTransients(false);
		lastSelected = -1;
		syncSelectedChannel();
		initSmoothedToTargets();
	}

	void onReset() override {
		resetAllDefaults();
	}

	json_t* dataToJson() override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		syncSelectedChannel();
		syncDelayStores();
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "signalMode", json_integer(signalMode));
		json_object_set_new(rootJ, "curve", json_integer(curve));
		json_object_set_new(rootJ, "panLaw", json_integer(panLaw));
		json_object_set_new(rootJ, "recordingMode", json_integer(recordingMode));
		json_object_set_new(rootJ, "masterXfaderMode", json_integer(masterXfaderMode));
		json_t* ft = json_array();
		json_t* fq = json_array();
		json_t* fp = json_array();
		for (int c = 0; c < CHANNELS; c++) {
			json_array_append_new(ft, json_integer(storedFilterType[c]));
			json_array_append_new(fq, json_real(storedFilterQPos[c]));
			json_array_append_new(fp, json_integer(storedPhaseInvert[c] ? 1 : 0));
		}
		json_object_set_new(rootJ, "filterType", ft);
		json_object_set_new(rootJ, "filterQ", fq);
		json_object_set_new(rootJ, "phaseInvert", fp);
		json_t* cnamesJ = json_array();
		for (int c = 0; c < CHANNELS; c++)
			json_array_append_new(cnamesJ, json_string(channelNames[c].c_str()));
		json_object_set_new(rootJ, "channelNames", cnamesJ);
		json_t* cgroupsJ = json_array();
		for (int c = 0; c < 16; c++)
			json_array_append_new(cgroupsJ, json_integer(groupAssign[c]));
		json_object_set_new(rootJ, "channelGroups", cgroupsJ);
		json_t* dm = json_array();
		json_t* rt = json_array();
		json_t* fm = json_array();
		json_t* ss = json_array();
		for (int s = 0; s < SLOTS; s++) {
			json_array_append_new(dm, json_integer(delayMode[s]));
			json_array_append_new(rt, json_integer(reverseType[s]));
			json_array_append_new(fm, json_real(storedFreeMs[s]));
			json_array_append_new(ss, json_integer(storedSyncedStep[s]));
		}
		json_object_set_new(rootJ, "delayMode", dm);
		json_object_set_new(rootJ, "reverseType", rt);
		json_object_set_new(rootJ, "storedDelayFreeMs", fm);
		json_object_set_new(rootJ, "storedDelaySyncedStep", ss);
		return rootJ;
	}

	// Applies a data object. keepCurrent=true: missing fields keep current
	// values (imports). keepCurrent=false: missing fields fall back to
	// defaults (patch load). Caller must hold dataMutex.
	void applyDataObject(json_t* rootJ, bool keepCurrent) {
		auto getInt = [&](const char* key, int fallback) -> int {
			json_t* v = json_object_get(rootJ, key);
			if (v && json_is_number(v))
				return (int) std::round(json_number_value(v));
			return fallback;
		};
		if (!keepCurrent) {
			signalMode = 0;
			curve = 0;
			panLaw = 0;
			recordingMode = 1;
			masterXfaderMode = 0;
			for (int c = 0; c < CHANNELS; c++) {
				storedFilterType[c] = 0;
				storedFilterQPos[c] = defaultQPos();
				storedPhaseInvert[c] = false;
			}
			for (int s = 0; s < SLOTS; s++) {
				delayMode[s] = 0;
				reverseType[s] = 0;
				storedFreeMs[s] = 375.f;
				storedSyncedStep[s] = 8;
			}
		}
		signalMode = clampi(getInt("signalMode", signalMode), 0, 1);
		curve = clampi(getInt("curve", curve), 0, 2);
		panLaw = clampi(getInt("panLaw", panLaw), 0, 2);
		recordingMode = clampi(getInt("recordingMode", recordingMode), 0, 5);
		masterXfaderMode = clampi(getInt("masterXfaderMode", masterXfaderMode), 0, 1);

		json_t* ft = json_object_get(rootJ, "filterType");
		if (ft && json_is_array(ft)) {
			for (int c = 0; c < CHANNELS && c < (int) json_array_size(ft); c++) {
				json_t* v = json_array_get(ft, c);
				if (v && json_is_number(v))
					storedFilterType[c] = clampi((int) std::round(json_number_value(v)), 0, 2);
			}
		}
		json_t* fq = json_object_get(rootJ, "filterQ");
		if (fq && json_is_array(fq)) {
			for (int c = 0; c < CHANNELS && c < (int) json_array_size(fq); c++) {
				json_t* v = json_array_get(fq, c);
				if (v && json_is_number(v))
					storedFilterQPos[c] = clampf(sanitizef((float) json_number_value(v)), 0.f, 1.f);
			}
		}
		json_t* fp = json_object_get(rootJ, "phaseInvert");
		if (fp && json_is_array(fp)) {
			for (int c = 0; c < CHANNELS && c < (int) json_array_size(fp); c++) {
				json_t* v = json_array_get(fp, c);
				if (v && json_is_number(v))
					storedPhaseInvert[c] = json_number_value(v) > 0.5;
			}
		}
		json_t* cn = json_object_get(rootJ, "channelNames");
		if (cn && json_is_array(cn)) {
			for (int c = 0; c < CHANNELS && c < (int) json_array_size(cn); c++) {
				json_t* v = json_array_get(cn, c);
				if (v && json_is_string(v))
					channelNames[c] = sanitizeChannelName(json_string_value(v));
			}
		}
		json_t* cgJ = json_object_get(rootJ, "channelGroups");
		if (cgJ && json_is_array(cgJ)) {
			for (int c = 0; c < 16; c++) {
				json_t* v = json_array_get(cgJ, c);
				groupAssign[c] = (v && json_is_number(v)) ? clampi((int) std::round(json_number_value(v)), 0, GROUP_COUNT) : 0;
			}
		} else if (!keepCurrent) {
			for (int c = 0; c < 16; c++)
				groupAssign[c] = 0;
		}
		auto getIntArr = [&](const char* key, int* arr, int count, int lo, int hi) {
			json_t* a = json_object_get(rootJ, key);
			if (a && json_is_array(a)) {
				for (int i = 0; i < count && i < (int) json_array_size(a); i++) {
					json_t* v = json_array_get(a, i);
					if (v && json_is_number(v))
						arr[i] = clampi((int) std::round(json_number_value(v)), lo, hi);
				}
			}
		};
		auto getFloatArr = [&](const char* key, float* arr, int count, float lo, float hi) {
			json_t* a = json_object_get(rootJ, key);
			if (a && json_is_array(a)) {
				for (int i = 0; i < count && i < (int) json_array_size(a); i++) {
					json_t* v = json_array_get(a, i);
					if (v && json_is_number(v))
						arr[i] = clampf(sanitizef((float) json_number_value(v)), lo, hi);
				}
			}
		};
		getIntArr("delayMode", delayMode, SLOTS, 0, 1);
		getIntArr("reverseType", reverseType, SLOTS, 0, 1);
		getFloatArr("storedDelayFreeMs", storedFreeMs, SLOTS, 1.f, 2000.f);
		getIntArr("storedDelaySyncedStep", storedSyncedStep, SLOTS, 0, 12);
	}

	void afterDataLoad(bool fxOnly) {
		// Detail params and delay params come from stored arrays (authority).
		int sel = selectedChannel();
		params[SEL_FILTER_TYPE_PARAM].setValue((float) storedFilterType[sel]);
		params[SEL_FILTER_RESONANCE_PARAM].setValue(storedFilterQPos[sel]);
		params[SEL_PHASE_INVERT_PARAM].setValue(storedPhaseInvert[sel] ? 1.f : 0.f);
		lastSelected = -1;
		syncSelectedChannel();
		for (int s = 0; s < SLOTS; s++) {
			setDelayParamFromStore(s);
			prevFxType[s] = fxType(s);
		}
		clearTransients(fxOnly);
		initSmoothedToTargets();
		channelClipboard.has = false;
		effectsClipboard.has = false;
		refreshChannelPortNames();
		syncBridgeNames();
	}

	void dataFromJson(json_t* rootJ) override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		if (!rootJ) {
			afterDataLoad(false);
			return;
		}
		applyDataObject(rootJ, false);
		afterDataLoad(false);
	}

	json_t* fxParamsToJson() {
		json_t* obj = json_object();
		for (int id = FX_PARAMS_BASE; id < FX_PARAMS_BASE + SLOTS * FX_PARAM_COUNT; id++) {
			char key[16];
			std::snprintf(key, sizeof(key), "%d", id);
			json_object_set_new(obj, key, json_real((double) paramVal(id)));
		}
		return obj;
	}

	json_t* allParamsToJson() {
		json_t* obj = json_object();
		for (int id = 0; id < PARAMS_LEN; id++) {
			char key[16];
			std::snprintf(key, sizeof(key), "%d", id);
			json_object_set_new(obj, key, json_real((double) paramVal(id)));
		}
		return obj;
	}

	bool validWrapper(json_t* rootJ, bool preset) {
		if (!rootJ || !json_is_object(rootJ))
			return false;
		json_t* pluginJ = json_object_get(rootJ, "plugin");
		json_t* moduleJ = json_object_get(rootJ, "module");
		json_t* verJ = json_object_get(rootJ, "formatVersion");
		json_t* kindJ = json_object_get(rootJ, "kind");
		if (!pluginJ || !json_is_string(pluginJ) || std::string(json_string_value(pluginJ)) != "Crossfire")
			return false;
		if (!moduleJ || !json_is_string(moduleJ) || std::string(json_string_value(moduleJ)) != "Crossfire")
			return false;
		if (!verJ || !json_is_integer(verJ) || json_integer_value(verJ) != 1)
			return false;
		if (preset) {
			if (!kindJ || !json_is_string(kindJ) || std::string(json_string_value(kindJ)) != "masterEffectsPreset")
				return false;
		}
		else {
			if (kindJ)
				return false;
		}
		return json_object_get(rootJ, "params") && json_is_object(json_object_get(rootJ, "params"))
			&& json_object_get(rootJ, "data") && json_is_object(json_object_get(rootJ, "data"));
	}

	void applyParamsObject(json_t* paramsJ, int firstId, int lastIdExclusive) {
		if (!paramsJ || !json_is_object(paramsJ))
			return;
		for (int id = firstId; id < lastIdExclusive; id++) {
			char key[16];
			std::snprintf(key, sizeof(key), "%d", id);
			json_t* v = json_object_get(paramsJ, key);
			if (v && json_is_number(v)) {
				float val = sanitizef((float) json_number_value(v));
				auto* pq = paramQuantities[id];
				if (pq)
					pq->setValue(clampf(val, pq->getMinValue(), pq->getMaxValue()));
				else
					params[id].setValue(val);
			}
		}
	}

	void snapshotEffectsClipboard() {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		writeDelayStoreFromParam(0);
		writeDelayStoreFromParam(1);
		effectsClipboard.has = true;
		for (int i = 0; i < SLOTS * FX_PARAM_COUNT; i++)
			effectsClipboard.fxParams[i] = paramVal(FX_PARAMS_BASE + i);
		for (int s = 0; s < SLOTS; s++) {
			effectsClipboard.delayModes[s] = delayMode[s];
			effectsClipboard.reverseTypes[s] = reverseType[s];
			effectsClipboard.freeMs[s] = storedFreeMs[s];
			effectsClipboard.syncedSteps[s] = storedSyncedStep[s];
		}
	}

	void pasteEffectsClipboard() {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		if (!effectsClipboard.has)
			return;
		for (int i = 0; i < SLOTS * FX_PARAM_COUNT; i++)
			params[FX_PARAMS_BASE + i].setValue(effectsClipboard.fxParams[i]);
		for (int s = 0; s < SLOTS; s++) {
			delayMode[s] = effectsClipboard.delayModes[s];
			reverseType[s] = effectsClipboard.reverseTypes[s];
			storedFreeMs[s] = effectsClipboard.freeMs[s];
			storedSyncedStep[s] = effectsClipboard.syncedSteps[s];
			setDelayParamFromStore(s);
			prevFxType[s] = fxType(s);
		}
		clearTransients(true);
		initSmoothedToTargets();
	}

	void saveMasterEffectsPresetDialog() {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "plugin", json_string("Crossfire"));
		json_object_set_new(rootJ, "module", json_string("Crossfire"));
		json_object_set_new(rootJ, "formatVersion", json_integer(1));
		json_object_set_new(rootJ, "kind", json_string("masterEffectsPreset"));
		json_object_set_new(rootJ, "params", fxParamsToJson());
		json_t* dataJ = json_object();
		json_t* dm = json_array(), * rt = json_array(), * fm = json_array(), * ss = json_array();
		{
			std::lock_guard<std::recursive_mutex> lock(dataMutex);
			writeDelayStoreFromParam(0);
			writeDelayStoreFromParam(1);
			for (int s = 0; s < SLOTS; s++) {
				json_array_append_new(dm, json_integer(delayMode[s]));
				json_array_append_new(rt, json_integer(reverseType[s]));
				json_array_append_new(fm, json_real(storedFreeMs[s]));
				json_array_append_new(ss, json_integer(storedSyncedStep[s]));
			}
		}
		json_object_set_new(dataJ, "delayMode", dm);
		json_object_set_new(dataJ, "reverseType", rt);
		json_object_set_new(dataJ, "storedDelayFreeMs", fm);
		json_object_set_new(dataJ, "storedDelaySyncedStep", ss);
		json_object_set_new(rootJ, "data", dataJ);
		char* path = osdialog_file(OSDIALOG_SAVE, NULL, "crossfire-master-effects-preset.json", NULL);
		if (path) {
			FILE* f = std::fopen(path, "w");
			if (f) {
				char* s = json_dumps(rootJ, JSON_INDENT(2));
				if (s) {
					std::fputs(s, f);
					std::free(s);
				}
				std::fclose(f);
			}
			std::free(path);
		}
		json_decref(rootJ);
	}

	bool loadMasterEffectsPresetDialog() {
		char* path = osdialog_file(OSDIALOG_OPEN, NULL, NULL, NULL);
		if (!path)
			return false;
		FILE* f = std::fopen(path, "r");
		std::free(path);
		if (!f)
			return false;
		json_error_t error;
		json_t* rootJ = json_loadf(f, 0, &error);
		std::fclose(f);
		if (!rootJ)
			return false;
		bool ok = false;
		if (validWrapper(rootJ, true)) {
			std::lock_guard<std::recursive_mutex> lock(dataMutex);
			applyParamsObject(json_object_get(rootJ, "params"), FX_PARAMS_BASE, FX_PARAMS_BASE + SLOTS * FX_PARAM_COUNT);
			applyDataObject(json_object_get(rootJ, "data"), true);
			afterDataLoad(true);
			ok = true;
		}
		json_decref(rootJ);
		return ok;
	}

	void exportMixerConfigDialog() {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "plugin", json_string("Crossfire"));
		json_object_set_new(rootJ, "module", json_string("Crossfire"));
		json_object_set_new(rootJ, "formatVersion", json_integer(1));
		json_object_set_new(rootJ, "params", allParamsToJson());
		json_object_set_new(rootJ, "data", dataToJson());
		char* path = osdialog_file(OSDIALOG_SAVE, NULL, "crossfire-mixer-config.json", NULL);
		if (path) {
			FILE* f = std::fopen(path, "w");
			if (f) {
				char* s = json_dumps(rootJ, JSON_INDENT(2));
				if (s) {
					std::fputs(s, f);
					std::free(s);
				}
				std::fclose(f);
			}
			std::free(path);
		}
		json_decref(rootJ);
	}

	bool importMixerConfigDialog() {
		char* path = osdialog_file(OSDIALOG_OPEN, NULL, NULL, NULL);
		if (!path)
			return false;
		FILE* f = std::fopen(path, "r");
		std::free(path);
		if (!f)
			return false;
		json_error_t error;
		json_t* rootJ = json_loadf(f, 0, &error);
		std::fclose(f);
		if (!rootJ)
			return false;
		bool ok = false;
		if (validWrapper(rootJ, false)) {
			std::lock_guard<std::recursive_mutex> lock(dataMutex);
			applyParamsObject(json_object_get(rootJ, "params"), 0, PARAMS_LEN);
			applyDataObject(json_object_get(rootJ, "data"), true);
			{
				json_t* dataJ = json_object_get(rootJ, "data");
				json_t* cgJ = dataJ ? json_object_get(dataJ, "channelGroups") : nullptr;
				if (!cgJ || !json_is_array(cgJ)) {
					for (int c = 0; c < 16; c++)
						groupAssign[c] = 0;
				}
			}
			afterDataLoad(false);
			ok = true;
		}
		json_decref(rootJ);
		return ok;
	}
};

// Out-of-class definition required for odr-use of the constexpr array
// (Windows/MinGW linker); initializer lives in the class declaration.
constexpr float Crossfire::SYNCED_BEATS[13];

struct CrossfireWidget : ModuleWidget {
	CrossfireWidget(Crossfire* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/Crossfire.svg")));

		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Top band (2026-12-12 Chunk 5 redesign): selected-channel filter editor,
		// master section and crossfader first, so focused editing and live
		// performance controls are reached before the strips. Creation order
		// matches panel order here; strips below keep per-strip creation order
		// with row-wise RackAccess order (documented mixer exception).
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(80.f, 34.f), module, Crossfire::SEL_CHANNEL_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(200.f, 34.f), module, Crossfire::SEL_FILTER_TYPE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(320.f, 34.f), module, Crossfire::SEL_FILTER_RESONANCE_PARAM));
		addParam(createParamCentered<CKSS>(Vec(440.f, 34.f), module, Crossfire::SEL_PHASE_INVERT_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(560.f, 34.f), module, Crossfire::MASTER_COMPRESSOR_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(680.f, 34.f), module, Crossfire::MASTER_WARMTH_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(800.f, 34.f), module, Crossfire::MASTER_LEVEL_PARAM));
		addParam(createParamCentered<CKSS>(Vec(920.f, 34.f), module, Crossfire::MASTER_MUTE_PARAM));
		addParam(createParamCentered<CKSS>(Vec(1040.f, 34.f), module, Crossfire::MASTER_PROTECTION_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(80.f, 60.f), module, Crossfire::MASTER_DJ_FILTER_PARAM));
		addInput(createInputCentered<PJ301MPort>(Vec(200.f, 60.f), module, Crossfire::MASTER_DJ_FILTER_CV));
		addParam(createParamCentered<CKSSThree>(Vec(320.f, 60.f), module, Crossfire::MASTER_DJ_CV_MODE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(440.f, 60.f), module, Crossfire::MASTER_DJ_CV_AMOUNT_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(560.f, 60.f), module, Crossfire::MASTER_CROSSFADER_PARAM));
		addOutput(createOutputCentered<PJ301MPort>(Vec(680.f, 60.f), module, Crossfire::MASTER_LEFT_OUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(740.f, 60.f), module, Crossfire::MASTER_RIGHT_OUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(800.f, 60.f), module, Crossfire::POLY_REC_OUT));

		// Channels 1-8 complete per strip (tab order)
		for (int c = 0; c < Crossfire::CHANNELS; c++) {
			float x = 75.f + c * 110.f;
			addInput(createInputCentered<PJ301MPort>(Vec(x - 25.f, 84.f), module, Crossfire::chInputId(c, Crossfire::CH_A_IN)));
			addInput(createInputCentered<PJ301MPort>(Vec(x + 25.f, 84.f), module, Crossfire::chInputId(c, Crossfire::CH_B_IN)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 118.f), module, Crossfire::chParamId(c, Crossfire::CH_CROSSFADE)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 150.f), module, Crossfire::chParamId(c, Crossfire::CH_GAIN)));
			addParam(createParamCentered<CKSS>(Vec(x - 14.f, 176.f), module, Crossfire::chParamId(c, Crossfire::CH_MUTE)));
			addParam(createParamCentered<CKSS>(Vec(x + 14.f, 176.f), module, Crossfire::chParamId(c, Crossfire::CH_SOLO)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 202.f), module, Crossfire::chParamId(c, Crossfire::CH_PAN)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 234.f), module, Crossfire::chParamId(c, Crossfire::CH_FILTER_CUTOFF)));
			const int cvModes[3] = {Crossfire::CH_XFADE_CV_MODE, Crossfire::CH_PAN_CV_MODE, Crossfire::CH_FILTER_CV_MODE};
			const int cvAmts[3] = {Crossfire::CH_XFADE_CV_AMOUNT, Crossfire::CH_PAN_CV_AMOUNT, Crossfire::CH_FILTER_CV_AMOUNT};
			const int cvIns[3] = {Crossfire::CH_XFADE_CV, Crossfire::CH_PAN_CV, Crossfire::CH_FILTER_CV};
			for (int t = 0; t < 3; t++) {
				float y = 262.f + t * 26.f;
				addInput(createInputCentered<PJ301MPort>(Vec(x, y), module, Crossfire::chInputId(c, cvIns[t])));
				addParam(createParamCentered<CKSSThree>(Vec(x - 33.f, y), module, Crossfire::chParamId(c, cvModes[t])));
				addParam(createParamCentered<RoundBlackKnob>(Vec(x + 33.f, y), module, Crossfire::chParamId(c, cvAmts[t])));
			}
			addOutput(createOutputCentered<PJ301MPort>(Vec(x, 348.f), module, Crossfire::CH1_DIRECT_OUT + c));
		}

		// Returns 1-4 complete per loop
		for (int r = 0; r < Crossfire::RETURNS; r++) {
			float x = 975.f + r * 75.f;
			addInput(createInputCentered<PJ301MPort>(Vec(x - 18.f, 84.f), module, Crossfire::retInputId(r, Crossfire::RET_LEFT_IN)));
			addInput(createInputCentered<PJ301MPort>(Vec(x + 18.f, 84.f), module, Crossfire::retInputId(r, Crossfire::RET_RIGHT_IN)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 118.f), module, Crossfire::retParamId(r, Crossfire::RET_LEVEL)));
			addParam(createParamCentered<CKSS>(Vec(x, 146.f), module, Crossfire::retParamId(r, Crossfire::RET_MUTE)));
		}

		// Tempo clock (tabbed before FX slots)
		addInput(createInputCentered<PJ301MPort>(Vec(950.f, 66.f), module, Crossfire::TEMPO_CLOCK_IN));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(1030.f, 66.f), module, Crossfire::TEMPO_CLOCK_DIVISION_PARAM));

		// FX slots (grid positions in tab order)
		for (int s = 0; s < Crossfire::SLOTS; s++) {
			float baseX = (s == 0) ? 1280.f : 1600.f;
			int n = 0;
			auto pos = [&]() {
				Vec v(baseX + (n % 3) * 100.f, 92.f + (n / 3) * 28.f);
				n++;
				return v;
			};
			auto knob = [&](int pid) { addParam(createParamCentered<RoundBlackKnob>(pos(), module, pid)); };
			auto snap = [&](int pid) { addParam(createParamCentered<RoundBlackSnapKnob>(pos(), module, pid)); };
			auto sw3 = [&](int pid) { addParam(createParamCentered<CKSSThree>(pos(), module, pid)); };
			auto jack = [&](int iid) { addInput(createInputCentered<PJ301MPort>(pos(), module, iid)); };

			snap(Crossfire::fxParamId(s, Crossfire::FX_TYPE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_MIX));
			snap(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_DIV));
			jack(Crossfire::fxCvInputId(s, Crossfire::FXCV_STUTTER_DIV));
			sw3(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_DIV_CV_MODE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_DIV_CV_AMOUNT));
			knob(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_LEN));
			jack(Crossfire::fxCvInputId(s, Crossfire::FXCV_STUTTER_LEN));
			sw3(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_LEN_CV_MODE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_LEN_CV_AMOUNT));
			knob(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_AMT));
			jack(Crossfire::fxCvInputId(s, Crossfire::FXCV_STUTTER_AMT));
			sw3(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_AMT_CV_MODE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_STUTTER_AMT_CV_AMOUNT));
			knob(Crossfire::fxParamId(s, Crossfire::FX_DELAY_TIME));
			knob(Crossfire::fxParamId(s, Crossfire::FX_DELAY_FEEDBACK));
			jack(Crossfire::fxCvInputId(s, Crossfire::FXCV_DELAY_FEEDBACK));
			sw3(Crossfire::fxParamId(s, Crossfire::FX_DELAY_FB_CV_MODE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_DELAY_FB_CV_AMOUNT));
			knob(Crossfire::fxParamId(s, Crossfire::FX_DELAY_FB_FILTER));
			jack(Crossfire::fxCvInputId(s, Crossfire::FXCV_DELAY_DRYWET));
			sw3(Crossfire::fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_MODE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_AMOUNT));
			knob(Crossfire::fxParamId(s, Crossfire::FX_BITCRUSHER_AMOUNT));
			jack(Crossfire::fxCvInputId(s, Crossfire::FXCV_BITCRUSHER));
			sw3(Crossfire::fxParamId(s, Crossfire::FX_BITCRUSHER_CV_MODE));
			knob(Crossfire::fxParamId(s, Crossfire::FX_BITCRUSHER_CV_AMOUNT));
			snap(Crossfire::fxParamId(s, Crossfire::FX_REVERSE_LENGTH));
			knob(Crossfire::fxParamId(s, Crossfire::FX_DJ_FILTER));
		}

		// Channel groups column (amendment 2026-12-14): appended widgets, tab order last.
		for (int g = 1; g <= Crossfire::GROUP_COUNT; g++) {
			float y = 94.f + (float) (g - 1) * 80.f;
			addParam(createParamCentered<RoundBlackKnob>(Vec(1895.f, y), module, Crossfire::groupLevelParamId(g)));
			addParam(createParamCentered<CKSS>(Vec(1945.f, y), module, Crossfire::groupMuteParamId(g)));
			addParam(createParamCentered<CKSS>(Vec(1980.f, y), module, Crossfire::groupSoloParamId(g)));
		}

		// Master/utility controls moved to the top band above (Chunk 5 redesign).
	}

	void step() override {
		ModuleWidget::step();
		if (module) {
			auto* m = dynamic_cast<Crossfire*>(module);
			if (m) {
				if (m->renamePending && !m->renameFieldPtr.get()) {
					int c = m->renamePendingChannel;
					std::string txt = m->renamePendingText;
					m->renamePending = false;
					m->renameFieldPtr.set(NULL);
					m->commitChannelRename(c, txt);
				}
				if (!m->bridgeCapsWritten && !m->bridge.moduleId().empty()) {
					m->bridge.writeCaps();
					m->syncBridgeNames();
					m->bridgeCapsWritten = true;
				}
				m->bridge.step(system::getTime());
				m->processPortPrepares();
			}
		}
	}

	void withHistory(Crossfire* m, std::function<void()> fn) {
		json_t* oldJ = m->toJson();
		fn();
		history::ModuleChange* h = new history::ModuleChange;
		h->moduleId = m->id;
		h->oldModuleJ = oldJ;
		h->newModuleJ = m->toJson();
		APP->history->push(h);
	}

	void appendContextMenu(Menu* menu) override {
		Crossfire* m = dynamic_cast<Crossfire*>(module);
		if (!m)
			return;

		menu->addChild(new MenuSeparator);
		{
			int selChannel = m->selectedChannel();
		struct CfNameField : ui::TextField {
			Crossfire* module = nullptr;
			int channel = -1;
			void onChange(const ChangeEvent& e) override {
				ui::TextField::onChange(e);
				if (module) {
					module->renamePending = true;
					module->renamePendingChannel = channel;
					module->renamePendingText = text;
					module->renameFieldPtr = this;
				}
			}
			void onSelectKey(const event::SelectKey& e) override {
				if (e.action == GLFW_PRESS && (e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER)) {
					if (module && channel >= 0) {
							module->renamePending = false;
						module->commitChannelRename(channel, text);
					}
					ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
					if (overlay) overlay->requestDelete();
					e.consume(this);
					return;
				}
				if (e.key == GLFW_KEY_ESCAPE) {
					if (module)
						module->renamePending = false;
					ui::MenuOverlay* overlay = getAncestorOfType<ui::MenuOverlay>();
					if (overlay) overlay->requestDelete();
					e.consume(this);
					return;
				}
				ui::TextField::onSelectKey(e);
			}
		};
			CfNameField* nameField = new CfNameField;
			nameField->box.size.x = 220.f;
			nameField->module = m;
			nameField->channel = selChannel;
			nameField->text = m->channelNames[selChannel];
			nameField->placeholder = string::f("Rename Channel %d", selChannel + 1);
			menu->addChild(nameField);
		}
		menu->addChild(createMenuLabel("Channel copy/paste (uses Selected Channel)"));
		menu->addChild(createMenuItem("Copy selected channel settings", "", [=]() {
			std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
			m->channelClipboard = m->snapshotChannel(m->selectedChannel());
		}));
		menu->addChild(createMenuItem("Paste channel settings to selected channel", "", [=]() {
			if (!m->channelClipboard.has)
				return;
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				m->applyChannelClipboard(m->selectedChannel(), m->channelClipboard);
			});
		}));
		menu->addChild(createMenuItem("Copy selected channel to all channels", "", [=]() {
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				auto snap = m->snapshotChannel(m->selectedChannel());
				for (int c = 0; c < Crossfire::CHANNELS; c++)
					m->applyChannelClipboard(c, snap);
			});
		}));
		menu->addChild(createMenuItem("Reset selected channel to defaults", "", [=]() {
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				int sel = m->selectedChannel();
				Crossfire::ChannelClipboard d;
				d.has = true;
				d.mute = true;
				m->applyChannelClipboard(sel, d);
			});
		}));
		menu->addChild(createMenuItem("Reset all channels to defaults", "", [=]() {
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				Crossfire::ChannelClipboard d;
				d.has = true;
				d.mute = true;
				for (int c = 0; c < Crossfire::CHANNELS; c++)
					m->applyChannelClipboard(c, d);
			});
		}));

		menu->addChild(createMenuLabel("Master effects"));
		menu->addChild(createMenuItem("Copy master effects settings", "", [=]() {
			m->snapshotEffectsClipboard();
		}));
		menu->addChild(createMenuItem("Paste master effects settings", "", [=]() {
			if (!m->effectsClipboard.has)
				return;
			withHistory(m, [=]() { m->pasteEffectsClipboard(); });
		}));
		menu->addChild(createMenuItem("Reset master effects to defaults", "", [=]() {
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				for (int s = 0; s < Crossfire::SLOTS; s++) {
					m->params[Crossfire::fxParamId(s, Crossfire::FX_TYPE)].setValue(0.f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_MIX)].setValue(0.5f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_STUTTER_DIV)].setValue(2.f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_STUTTER_LEN)].setValue(0.5f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_STUTTER_AMT)].setValue(1.f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_DELAY_FEEDBACK)].setValue(0.3f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_DELAY_FB_FILTER)].setValue(1.f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_BITCRUSHER_AMOUNT)].setValue(0.25f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_REVERSE_LENGTH)].setValue(6.f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_DJ_FILTER)].setValue(0.f);
					const int modes[5] = {Crossfire::FX_STUTTER_DIV_CV_MODE, Crossfire::FX_STUTTER_LEN_CV_MODE, Crossfire::FX_STUTTER_AMT_CV_MODE, Crossfire::FX_DELAY_FB_CV_MODE, Crossfire::FX_BITCRUSHER_CV_MODE};
					for (int modeId : modes)
						m->params[Crossfire::fxParamId(s, modeId)].setValue(0.f);
					const int amts[6] = {Crossfire::FX_STUTTER_DIV_CV_AMOUNT, Crossfire::FX_STUTTER_LEN_CV_AMOUNT, Crossfire::FX_STUTTER_AMT_CV_AMOUNT, Crossfire::FX_DELAY_FB_CV_AMOUNT, Crossfire::FX_DELAY_DRYWET_CV_AMOUNT, Crossfire::FX_BITCRUSHER_CV_AMOUNT};
					for (int amtId : amts)
						m->params[Crossfire::fxParamId(s, amtId)].setValue(1.f);
					m->params[Crossfire::fxParamId(s, Crossfire::FX_DELAY_DRYWET_CV_MODE)].setValue(0.f);
					m->delayMode[s] = 0;
					m->reverseType[s] = 0;
					m->storedFreeMs[s] = 375.f;
					m->storedSyncedStep[s] = 8;
					m->setDelayParamFromStore(s);
					m->prevFxType[s] = 0;
					m->preparedPort[s] = -1;
					m->pendingPort[s] = false;
					m->resetSlotEffect(s);
				}
				m->initSmoothedToTargets();
			});
		}));
		menu->addChild(createMenuItem("Save master effects preset...", "", [=]() {
			m->saveMasterEffectsPresetDialog();
		}));
		menu->addChild(createMenuItem("Load master effects preset...", "", [=]() {
			json_t* oldJ = m->toJson();
			bool ok = m->loadMasterEffectsPresetDialog();
			if (!ok) {
				json_decref(oldJ);
				return;
			}
			history::ModuleChange* h = new history::ModuleChange;
			h->moduleId = m->id;
			h->oldModuleJ = oldJ;
			h->newModuleJ = m->toJson();
			APP->history->push(h);
		}));

		auto checklist = [&](const char* label, std::function<int()> getter, std::function<void(int)> setter, const std::vector<const char*>& names) {
			menu->addChild(createSubmenuItem(label, "", [=](Menu* sub) {
				for (size_t i = 0; i < names.size(); i++) {
					int v = (int) i;
					sub->addChild(createCheckMenuItem(names[i], "", [=]() { return getter() == v; }, [=]() {
						withHistory(m, [=]() { setter(v); });
					}));
				}
			}));
		};
		checklist("Crossfade curve", [=]() { return m->curve; }, [=](int v) { std::lock_guard<std::recursive_mutex> l(m->dataMutex); m->curve = v; }, {"Linear", "Logarithmic", "Cut"});
		checklist("Pan law", [=]() { return m->panLaw; }, [=](int v) { std::lock_guard<std::recursive_mutex> l(m->dataMutex); m->panLaw = v; }, {"Linear", "-3 dB", "-6 dB"});
		checklist("Signal Mode", [=]() { return m->signalMode; }, [=](int v) { m->setSignalMode(v); }, {"Audio", "CV"});
		checklist("Polyphonic recording out", [=]() { return m->recordingMode; }, [=](int v) { std::lock_guard<std::recursive_mutex> l(m->dataMutex); m->recordingMode = v; }, {"Off", "Master only", "Stems only", "Returns only", "Master, stems, and returns", "Master, stems, returns, and effects"});
		checklist("Master crossfader mode", [=]() { return m->masterXfaderMode; }, [=](int v) { std::lock_guard<std::recursive_mutex> l(m->dataMutex); m->masterXfaderMode = v; }, {"Dry/Wet", "A/B"});
		menu->addChild(createSubmenuItem("Channel groups", "", [=](Menu* sub) {
			for (int g = 1; g <= Crossfire::GROUP_COUNT; g++) {
				int count = m->groupMemberCount(g);
				sub->addChild(createSubmenuItem(
					string::f("Group %d (%d channel%s)", g, count, count == 1 ? "" : "s"), "",
					[=](Menu* sub2) {
						for (int ch = 0; ch < 16; ch++) {
							bool assigned = m->groupAssign[ch] == g;
							sub2->addChild(createMenuItem(
								string::f("Channel %d", ch + 1), assigned ? "\u2713" : "",
								[=]() {
									withHistory(m, [=]() {
										std::lock_guard<std::recursive_mutex> l(m->dataMutex);
										m->groupAssign[ch] = assigned ? 0 : g;
									});
								}));
						}
					}));
			}
		}));
		for (int s = 0; s < Crossfire::SLOTS; s++) {
			char label[32];
			std::snprintf(label, sizeof(label), "FX %d Delay Mode", s + 1);
			int slot = s;
			checklist(label, [=]() { return m->delayMode[slot]; }, [=](int v) { m->setDelayMode(slot, v); }, {"Clock-synced", "Free-running"});
		}
		for (int s = 0; s < Crossfire::SLOTS; s++) {
			char label[32];
			std::snprintf(label, sizeof(label), "FX %d Reverse Type", s + 1);
			int slot = s;
			checklist(label, [=]() { return m->reverseType[slot]; }, [=](int v) { std::lock_guard<std::recursive_mutex> l(m->dataMutex); m->reverseType[slot] = v; }, {"Buffer-based", "Granular"});
		}

		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuItem("Export mixer config (JSON)...", "", [=]() {
			m->exportMixerConfigDialog();
		}));
		menu->addChild(createMenuItem("Import mixer config (JSON)...", "", [=]() {
			json_t* oldJ = m->toJson();
			bool ok = m->importMixerConfigDialog();
			if (!ok) {
				json_decref(oldJ);
				return;
			}
			history::ModuleChange* h = new history::ModuleChange;
			h->moduleId = m->id;
			h->oldModuleJ = oldJ;
			h->newModuleJ = m->toJson();
			APP->history->push(h);
		}));
		menu->addChild(createMenuItem("Reset mixer config", "", [=]() {
			withHistory(m, [=]() { m->resetAllDefaults(); });
		}));
	}
};

Model* modelCrossfire = createModel<Crossfire, CrossfireWidget>("Crossfire");
