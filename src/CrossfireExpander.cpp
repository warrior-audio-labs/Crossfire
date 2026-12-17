#include "plugin.hpp"
#include "CrossfireExpanderMessages.hpp"
#include "MantraBridge.hpp"
#include <algorithm>
#include <cmath>
#include <mutex>

static float cfexpSanitize(float x) {
	return std::isfinite(x) ? x : 0.f;
}
static float cfexpClamp(float x, float lo, float hi) {
	return x < lo ? lo : (x > hi ? hi : x);
}
static int cfexpClampi(int v, int lo, int hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}
static float cfexpDbToLinear(float db) {
	return db <= -90.f ? 0.f : std::pow(10.f, db / 20.f);
}
static float cfexpCentreSnap(float v, float centre) {
	return std::fabs(v - centre) <= 0.01f ? centre : v;
}

struct CfExpGainDbParamQuantity : ParamQuantity {
	float getDisplayValue() override {
		return getValue();
	}
	void setDisplayValue(float displayValue) override {
		setValue(clamp(cfexpSanitize(displayValue), getMinValue(), getMaxValue()));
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

struct CfExpPanParamQuantity : ParamQuantity {
	float getDisplayValue() override {
		return cfexpClamp(cfexpSanitize(getValue()), -1.f, 1.f) * 100.f;
	}
	void setDisplayValue(float displayValue) override {
		setValue(cfexpClamp(cfexpSanitize(displayValue) / 100.f, -1.f, 1.f));
	}
	std::string getDisplayValueString() override {
		float v = cfexpClamp(cfexpSanitize(getValue()), -1.f, 1.f);
		int pct = (int) std::round(std::fabs(v) * 100.f);
		if (pct <= 0)
			return "Center";
		if (v < 0.f)
			return string::f("%d%% left", pct);
		return string::f("%d%% right", pct);
	}
};

struct CfExpChannelCrossfaderQuantity : ParamQuantity {
	float getDisplayValue() override {
		return cfexpClamp(cfexpSanitize(getValue()), 0.f, 1.f) * 100.f;
	}
	std::string getDisplayValueString() override {
		float p = cfexpClamp(cfexpSanitize(getValue()), 0.f, 1.f);
		if (std::fabs(p - 0.5f) <= 0.01f)
			return "50% A-to-B, silence at centre";
		return string::f("%d%% A-to-B", (int) std::lround(p * 100.f));
	}
	void setDisplayValue(float displayValue) override {
		setValue(cfexpClamp(cfexpSanitize(displayValue) / 100.f, 0.f, 1.f));
	}
};

struct CfExpHzQuantity : ParamQuantity {
	float expMin = 20.f;
	float expMax = 20000.f;
	float toHz(float pos) const {
		float t = cfexpClamp(cfexpSanitize(pos), 0.f, 1.f);
		return expMin * std::pow(expMax / expMin, t);
	}
	float getDisplayValue() override {
		return toHz(getValue());
	}
	void setDisplayValue(float displayValue) override {
		float hz = cfexpClamp(cfexpSanitize(displayValue), expMin, expMax);
		setValue(std::log(hz / expMin) / std::log(expMax / expMin));
	}
	std::string getUnit() override { return " Hz"; }
	int getDisplayPrecision() override { return 0; }
};

struct CfExpQQuantity : ParamQuantity {
	float getDisplayValue() override {
		float t = cfexpClamp(cfexpSanitize(getValue()), 0.f, 1.f);
		return 0.7f * std::pow(10.f / 0.7f, t);
	}
	std::string getDisplayValueString() override {
		return string::f("Q %.1f", (double) getDisplayValue());
	}
	void setDisplayValue(float displayValue) override {
		float q = cfexpClamp(cfexpSanitize(displayValue), 0.7f, 10.f);
		setValue(std::log(q / 0.7f) / std::log(10.f / 0.7f));
	}
};

struct CfExpBiquad {
	float x1 = 0.f, x2 = 0.f, y1 = 0.f, y2 = 0.f;
	void reset() { x1 = x2 = y1 = y2 = 0.f; }
	float process(float in, float b0, float b1, float b2, float a1, float a2) {
		float x = cfexpSanitize(in);
		float y = cfexpSanitize(b0) * x + cfexpSanitize(b1) * x1 + cfexpSanitize(b2) * x2 - cfexpSanitize(a1) * y1 - cfexpSanitize(a2) * y2;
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

struct CfExpFilterCoeffs {
	float b0, b1, b2, a1, a2;
};

static CfExpFilterCoeffs cfexpMakeCoeffs(float freqHz, float q, int mode, double sr) {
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
	CfExpFilterCoeffs c;
	c.b0 = (float) (b0 * inv);
	c.b1 = (float) (b1 * inv);
	c.b2 = (float) (b2 * inv);
	c.a1 = (float) (a1 * inv);
	c.a2 = (float) (a2 * inv);
	return c;
}

// Crossfire Expander: channels 9-16. Placed immediately right of Crossfire,
// it adds eight full channel strips whose stereo sums and recording stems
// are handed to the main module through expander messages, so expander
// channels share the main returns, FX slots, master chain, and recording
// output. Curve, pan law, and Signal Mode come from the main module.
struct CrossfireExpander : Module {
	static constexpr int CHANNELS = 8;
	static constexpr int FIRST_CHANNEL = 8; // zero-based; spoken 9-16

	enum ChannelParam {
		CH_CROSSFADE = 0, CH_GAIN, CH_MUTE, CH_SOLO, CH_PAN, CH_FILTER_CUTOFF,
		CH_XFADE_CV_MODE, CH_XFADE_CV_AMOUNT, CH_PAN_CV_MODE, CH_PAN_CV_AMOUNT,
		CH_FILTER_CV_MODE, CH_FILTER_CV_AMOUNT, CH_PARAM_COUNT
	};
	static constexpr int SELECTED_PARAMS_BASE = CHANNELS * CH_PARAM_COUNT;
	static constexpr int SEL_CHANNEL_PARAM = SELECTED_PARAMS_BASE + 0;
	static constexpr int SEL_FILTER_TYPE_PARAM = SELECTED_PARAMS_BASE + 1;
	static constexpr int SEL_FILTER_RESONANCE_PARAM = SELECTED_PARAMS_BASE + 2;
	static constexpr int SEL_PHASE_INVERT_PARAM = SELECTED_PARAMS_BASE + 3;
	static constexpr int PARAMS_LEN = SELECTED_PARAMS_BASE + 4;

	static constexpr int chParamId(int c, int p) { return c * CH_PARAM_COUNT + p; }

	enum ChannelInput {
		CH_A_IN = 0, CH_B_IN, CH_XFADE_CV, CH_PAN_CV, CH_FILTER_CV, CH_INPUT_COUNT
	};
	static constexpr int INPUTS_LEN = CHANNELS * CH_INPUT_COUNT;
	static constexpr int chInputId(int c, int i) { return c * CH_INPUT_COUNT + i; }

	enum OutputId {
		CH9_DIRECT_OUT = 0,
		CH10_DIRECT_OUT,
		CH11_DIRECT_OUT,
		CH12_DIRECT_OUT,
		CH13_DIRECT_OUT,
		CH14_DIRECT_OUT,
		CH15_DIRECT_OUT,
		CH16_DIRECT_OUT,
		OUTPUTS_LEN
	};
	enum LightId { LIGHTS_LEN };

	// Context state received from the main module each sample.
	int signalMode = 0;
	int curve = 0;
	int panLaw = 0;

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

	float xfadeSmooth[CHANNELS] = {};
	float gainSmooth[CHANNELS] = {};
	float panSmooth[CHANNELS] = {};
	float filterLogFreq[CHANNELS] = {};
	CfExpBiquad chFilter[CHANNELS];

	int lastSelected = -1;
	int lastSelType = -1;
	float lastSelQ = -1.f;
	int lastSelPhase = -1;

	std::recursive_mutex dataMutex;

	CrossfireExpander() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

		// Message buffers for main-to-expander direction (we receive).
		leftExpander.producerMessage = new CrossfireMainToExpMsg();
		leftExpander.consumerMessage = new CrossfireMainToExpMsg();

		for (int c = 0; c < CHANNELS; c++) {
			int n = FIRST_CHANNEL + c + 1;
			configParam<CfExpChannelCrossfaderQuantity>(chParamId(c, CH_CROSSFADE), 0.f, 1.f, 0.5f, string::f("Channel %d Crossfader", n));
			configParam<CfExpGainDbParamQuantity>(chParamId(c, CH_GAIN), -90.f, 90.f, 0.f, string::f("Channel %d Gain", n));
			configSwitch(chParamId(c, CH_MUTE), 0.f, 1.f, 1.f, string::f("Channel %d Mute", n), {"Off", "On"});
			configSwitch(chParamId(c, CH_SOLO), 0.f, 1.f, 0.f, string::f("Channel %d Solo", n), {"Off", "On"});
			configParam<CfExpPanParamQuantity>(chParamId(c, CH_PAN), -1.f, 1.f, 0.f, string::f("Channel %d Pan", n));
			configParam<CfExpHzQuantity>(chParamId(c, CH_FILTER_CUTOFF), 0.f, 1.f, 1.f, string::f("Channel %d Filter Cutoff", n));
			configSwitch(chParamId(c, CH_XFADE_CV_MODE), 0.f, 2.f, 0.f, string::f("Channel %d Crossfader CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(chParamId(c, CH_XFADE_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("Channel %d Crossfader CV Amount", n), "%", 0.f, 100.f);
			configSwitch(chParamId(c, CH_PAN_CV_MODE), 0.f, 2.f, 0.f, string::f("Channel %d Pan CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(chParamId(c, CH_PAN_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("Channel %d Pan CV Amount", n), "%", 0.f, 100.f);
			configSwitch(chParamId(c, CH_FILTER_CV_MODE), 0.f, 2.f, 0.f, string::f("Channel %d Filter Cutoff CV Mode", n), {"Off", "Attenuator", "Attenuverter"});
			configParam(chParamId(c, CH_FILTER_CV_AMOUNT), 0.f, 1.f, 1.f, string::f("Channel %d Filter Cutoff CV Amount", n), "%", 0.f, 100.f);

			configInput(chInputId(c, CH_A_IN), string::f("Channel %d A Input", n));
			configInput(chInputId(c, CH_B_IN), string::f("Channel %d B Input", n));
			configInput(chInputId(c, CH_XFADE_CV), string::f("Channel %d Crossfader CV Input", n));
			configInput(chInputId(c, CH_PAN_CV), string::f("Channel %d Pan CV Input", n));
			configInput(chInputId(c, CH_FILTER_CV), string::f("Channel %d Filter Cutoff CV Input", n));
			configOutput(CH9_DIRECT_OUT + c, string::f("Channel %d Direct Output", n));
		}

		configSwitch(SEL_CHANNEL_PARAM, 0.f, 7.f, 0.f, "Selected Channel", {"Channel 9", "Channel 10", "Channel 11", "Channel 12", "Channel 13", "Channel 14", "Channel 15", "Channel 16"});
		paramQuantities[SEL_CHANNEL_PARAM]->snapEnabled = true;
		configSwitch(SEL_FILTER_TYPE_PARAM, 0.f, 2.f, 0.f, "Selected Channel Filter Type", {"Low-pass", "High-pass", "Band-pass"});
		paramQuantities[SEL_FILTER_TYPE_PARAM]->snapEnabled = true;
		configParam<CfExpQQuantity>(SEL_FILTER_RESONANCE_PARAM, 0.f, 1.f, 0.5077f, "Selected Channel Filter Resonance");
		configSwitch(SEL_PHASE_INVERT_PARAM, 0.f, 1.f, 0.f, "Selected Channel Phase Invert", {"Off", "On"});

		float qpos = std::log(2.7f / 0.7f) / std::log(10.f / 0.7f);
		for (int c = 0; c < CHANNELS; c++) {
			storedFilterType[c] = 0;
			storedFilterQPos[c] = qpos;
			storedPhaseInvert[c] = false;
			filterLogFreq[c] = std::log(20000.f);
		}
		initSmoothedToTargets();
		refreshChannelPortNames();
		initBridge();
	}

	~CrossfireExpander() {
		bridge.removeNames();
		bridge.removeCaps();
		delete (CrossfireMainToExpMsg*) leftExpander.producerMessage;
		delete (CrossfireMainToExpMsg*) leftExpander.consumerMessage;
	}

	float paramVal(int id) {
		return cfexpSanitize(params[id].getValue());
	}

	int selectedChannel() {
		return cfexpClampi((int) std::round(paramVal(SEL_CHANNEL_PARAM)), 0, CHANNELS - 1);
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
	int spokenChannel(int c) { return FIRST_CHANNEL + c + 1; }
	std::string defaultChannelInputName(int c, int kind) {
		int n = spokenChannel(c);
		switch (kind) {
			case CH_B_IN: return string::f("Channel %d B Input", n);
			case CH_XFADE_CV: return string::f("Channel %d Crossfader CV Input", n);
			case CH_PAN_CV: return string::f("Channel %d Pan CV Input", n);
			case CH_FILTER_CV: return string::f("Channel %d Filter Cutoff CV Input", n);
			default: return string::f("Channel %d A Input", n);
		}
	}
	std::string defaultChannelOutputName(int c) {
		return string::f("Channel %d Direct Output", spokenChannel(c));
	}
	void refreshChannelPortNames() {
		for (int c = 0; c < CHANNELS; c++) {
			std::string suffix = channelNames[c].empty() ? "" : (": " + channelNames[c]);
			for (int k = 0; k < CH_INPUT_COUNT; k++) {
				if (auto* info = getInputInfo(chInputId(c, k)))
					info->name = defaultChannelInputName(c, k) + suffix;
			}
			if (auto* info = getOutputInfo(CH9_DIRECT_OUT + c))
				info->name = defaultChannelOutputName(c) + suffix;
		}
	}
	void initBridge() {
		bridge.init(this, "Crossfire", "CrossfireExpander", "Crossfire Expander");
		bridge.renameKinds = {"channel"};
		bridge.invokeActions = {};
		bridge.onRename = [this](const std::string& kind, int index, const std::string& name, int /*contextIndex*/) -> std::string {
			if (kind != "channel")
				throw std::runtime_error("Unknown rename target.");
			int c = index - (FIRST_CHANNEL + 1);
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
			bridge.setTarget("channel", spokenChannel(c), channelNames[c]);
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
		bridge.setTarget("channel", spokenChannel(c), channelNames[c]);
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
		int mode = cfexpClampi((int) std::round(paramVal(modeId)), 0, 2);
		if (mode == 0)
			return 0.f;
		float s = cfexpClamp(cfexpSanitize(inputs[inputId].getVoltage(0)) / 10.f, -1.f, 1.f);
		float depth = cfexpClamp(paramVal(amountId), 0.f, 1.f);
		return mode == 1 ? std::max(s, 0.f) * depth : s * depth;
	}

	float curveGain(float d) {
		float dd = cfexpClamp(d, 0.f, 1.f);
		if (curve == 1)
			return std::sqrt(dd);
		if (curve == 2) {
			float t = cfexpClamp(dd / 0.25f, 0.f, 1.f);
			return t * t * (3.f - 2.f * t);
		}
		return dd;
	}

	void panGains(float p, float& Lg, float& Rg) {
		float pp = cfexpClamp(p, -1.f, 1.f);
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
		float t = cfexpClamp(pos, 0.f, 1.f);
		return lo * std::pow(hi / lo, t);
	}

	float expQFromPos(float pos) {
		return 0.7f * std::pow(10.f / 0.7f, cfexpClamp(pos, 0.f, 1.f));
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
		int t = cfexpClampi((int) std::round(paramVal(SEL_FILTER_TYPE_PARAM)), 0, 2);
		float q = cfexpClamp(paramVal(SEL_FILTER_RESONANCE_PARAM), 0.f, 1.f);
		int ph = paramVal(SEL_PHASE_INVERT_PARAM) > 0.5f ? 1 : 0;
		if (t != lastSelType) { storedFilterType[sel] = t; lastSelType = t; }
		if (q != lastSelQ) { storedFilterQPos[sel] = q; lastSelQ = q; }
		if (ph != lastSelPhase) { storedPhaseInvert[sel] = ph != 0; lastSelPhase = ph; }
	}

	float channelGainTarget(int c, bool anySolo, float grpGain = 1.f, bool grpMuted = false, bool grpSolo = false) {
		bool muted = paramVal(chParamId(c, CH_MUTE)) > 0.5f;
		bool soloed = paramVal(chParamId(c, CH_SOLO)) > 0.5f;
		bool active = !muted && !grpMuted && (!anySolo || soloed || grpSolo);
		return active ? cfexpDbToLinear(paramVal(chParamId(c, CH_GAIN))) * grpGain : 0.f;
	}

	void initSmoothedToTargets() {
		bool anySolo = false;
		for (int c = 0; c < CHANNELS; c++)
			if (paramVal(chParamId(c, CH_SOLO)) > 0.5f)
				anySolo = true;
		for (int c = 0; c < CHANNELS; c++) {
			xfadeSmooth[c] = cfexpCentreSnap(cfexpClamp(paramVal(chParamId(c, CH_CROSSFADE)) + cvDelta(chInputId(c, CH_XFADE_CV), chParamId(c, CH_XFADE_CV_MODE), chParamId(c, CH_XFADE_CV_AMOUNT)), 0.f, 1.f), 0.5f);
			gainSmooth[c] = channelGainTarget(c, anySolo);
			panSmooth[c] = cfexpCentreSnap(cfexpClamp(paramVal(chParamId(c, CH_PAN)) + cvDelta(chInputId(c, CH_PAN_CV), chParamId(c, CH_PAN_CV_MODE), chParamId(c, CH_PAN_CV_AMOUNT)), -1.f, 1.f), 0.f);
			float cpos = cfexpClamp(paramVal(chParamId(c, CH_FILTER_CUTOFF)) + cvDelta(chInputId(c, CH_FILTER_CV), chParamId(c, CH_FILTER_CV_MODE), chParamId(c, CH_FILTER_CV_AMOUNT)), 0.f, 1.f);
			filterLogFreq[c] = std::log(expHzFromPos(cpos, 20.f, 20000.f));
		}
	}

	void process(const ProcessArgs& args) override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		float smooth = cfexpClamp(args.sampleTime * 50.f, 0.f, 1.f);
		double sr = args.sampleRate > 0.0 ? args.sampleRate : 44100.0;

		Module* mainMod = leftExpander.module;
		bool linked = mainMod && mainMod->model == modelCrossfire;
		bool anySoloMain = false;
		float grpGainC[CHANNELS] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
		bool grpMutedC[CHANNELS] = {};
		bool grpSoloC[CHANNELS] = {};
		if (linked) {
			auto* inMsg = (CrossfireMainToExpMsg*) leftExpander.consumerMessage;
			if (inMsg) {
				anySoloMain = inMsg->anySolo;
				curve = cfexpClampi(inMsg->curve, 0, 2);
				panLaw = cfexpClampi(inMsg->panLaw, 0, 2);
				signalMode = cfexpClampi(inMsg->signalMode, 0, 1);
				for (int ec = 0; ec < CHANNELS; ec++) {
					float gv = inMsg->groupGain[ec];
					grpGainC[ec] = std::isfinite(gv) ? gv : 1.f;
					grpMutedC[ec] = inMsg->groupMuted[ec];
					grpSoloC[ec] = inMsg->groupSolo[ec];
				}
			}
		}

		syncSelectedChannel();

		bool anySoloExp = false;
		for (int c = 0; c < CHANNELS; c++)
			if (paramVal(chParamId(c, CH_SOLO)) > 0.5f)
				anySoloExp = true;
		bool anySolo = anySoloMain || anySoloExp;

		float chanL[CHANNELS] = {};
		float chanR[CHANNELS] = {};
		float stems[CHANNELS] = {};

		for (int c = 0; c < CHANNELS; c++) {
			float aIn = cfexpSanitize(inputs[chInputId(c, CH_A_IN)].getVoltage(0));
			float bIn = cfexpSanitize(inputs[chInputId(c, CH_B_IN)].getVoltage(0));
			float xTarget = cfexpCentreSnap(cfexpClamp(paramVal(chParamId(c, CH_CROSSFADE)) + cvDelta(chInputId(c, CH_XFADE_CV), chParamId(c, CH_XFADE_CV_MODE), chParamId(c, CH_XFADE_CV_AMOUNT)), 0.f, 1.f), 0.5f);
			xfadeSmooth[c] += (xTarget - xfadeSmooth[c]) * smooth;
			float d = std::fabs(xfadeSmooth[c] - 0.5f) * 2.f;
			float cg = curveGain(d);
			float mono = xfadeSmooth[c] < 0.5f ? aIn * cg : (xfadeSmooth[c] > 0.5f ? bIn * cg : 0.f);

			float gTarget = channelGainTarget(c, anySolo, grpGainC[c], grpMutedC[c], grpSoloC[c]);
			gainSmooth[c] += (gTarget - gainSmooth[c]) * smooth;
			mono *= gainSmooth[c];
			if (storedPhaseInvert[c])
				mono = -mono;

			if (signalMode == 0) {
				float cpos = cfexpClamp(paramVal(chParamId(c, CH_FILTER_CUTOFF)) + cvDelta(chInputId(c, CH_FILTER_CV), chParamId(c, CH_FILTER_CV_MODE), chParamId(c, CH_FILTER_CV_AMOUNT)), 0.f, 1.f);
				float freq = expHzFromPos(cpos, 20.f, 20000.f);
				filterLogFreq[c] += (std::log(freq) - filterLogFreq[c]) * smooth;
				float f = std::exp(filterLogFreq[c]);
				float q = expQFromPos(storedFilterQPos[c]);
				CfExpFilterCoeffs cf = cfexpMakeCoeffs(f, q, storedFilterType[c], sr);
				mono = chFilter[c].process(mono, cf.b0, cf.b1, cf.b2, cf.a1, cf.a2);
				if (storedFilterType[c] == 2 && q > 0.f)
					mono /= q;
			}
			stems[c] = mono;

			float pTarget = cfexpCentreSnap(cfexpClamp(paramVal(chParamId(c, CH_PAN)) + cvDelta(chInputId(c, CH_PAN_CV), chParamId(c, CH_PAN_CV_MODE), chParamId(c, CH_PAN_CV_AMOUNT)), -1.f, 1.f), 0.f);
			panSmooth[c] += (pTarget - panSmooth[c]) * smooth;
			float gl, gr;
			panGains(panSmooth[c], gl, gr);
			float stL = mono * gl;
			float stR = mono * gr;
			outputs[CH9_DIRECT_OUT + c].setVoltage(cfexpSanitize((stL + stR) * 0.5f));
			chanL[c] = stL;
			chanR[c] = stR;
		}

		if (linked) {
			auto* outMsg = (CrossfireExpToMainMsg*) mainMod->getRightExpander().producerMessage;
			if (outMsg) {
				for (int c = 0; c < CHANNELS; c++) {
					outMsg->mixL[c] = cfexpSanitize(chanL[c]);
					outMsg->mixR[c] = cfexpSanitize(chanR[c]);
					outMsg->stem[c] = cfexpSanitize(stems[c]);
				}
				outMsg->anySolo = anySoloExp;
				mainMod->getRightExpander().requestMessageFlip();
			}
		}
	}

	// ---- Channel clipboard (selected-channel editor pattern, local) ----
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
		s.cvModes[0] = cfexpClampi((int) std::round(paramVal(chParamId(c, CH_XFADE_CV_MODE))), 0, 2);
		s.cvModes[1] = cfexpClampi((int) std::round(paramVal(chParamId(c, CH_PAN_CV_MODE))), 0, 2);
		s.cvModes[2] = cfexpClampi((int) std::round(paramVal(chParamId(c, CH_FILTER_CV_MODE))), 0, 2);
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

	void resetExpanderDefaults() {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		Module::onReset();
		float qpos = 0.5077f;
		for (int c = 0; c < CHANNELS; c++) {
			storedFilterType[c] = 0;
			storedFilterQPos[c] = qpos;
			storedPhaseInvert[c] = false;
			chFilter[c].reset();
			channelNames[c].clear();
		}
		refreshChannelPortNames();
		syncBridgeNames();
		lastSelected = -1;
		syncSelectedChannel();
		initSmoothedToTargets();
	}

	void onReset() override {
		resetExpanderDefaults();
	}

	json_t* dataToJson() override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		syncSelectedChannel();
		json_t* rootJ = json_object();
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
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		if (rootJ) {
			json_t* ft = json_object_get(rootJ, "filterType");
			if (ft && json_is_array(ft)) {
				for (int c = 0; c < CHANNELS && c < (int) json_array_size(ft); c++) {
					json_t* v = json_array_get(ft, c);
					if (v && json_is_number(v))
						storedFilterType[c] = cfexpClampi((int) std::round(json_number_value(v)), 0, 2);
				}
			}
			json_t* fq = json_object_get(rootJ, "filterQ");
			if (fq && json_is_array(fq)) {
				for (int c = 0; c < CHANNELS && c < (int) json_array_size(fq); c++) {
					json_t* v = json_array_get(fq, c);
					if (v && json_is_number(v))
						storedFilterQPos[c] = cfexpClamp(cfexpSanitize((float) json_number_value(v)), 0.f, 1.f);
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
		}
		lastSelected = -1;
		syncSelectedChannel();
		for (int c = 0; c < CHANNELS; c++)
			chFilter[c].reset();
		initSmoothedToTargets();
		refreshChannelPortNames();
		syncBridgeNames();
	}
};

struct CrossfireExpanderWidget : ModuleWidget {
	CrossfireExpanderWidget(CrossfireExpander* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/CrossfireExpander.svg")));

		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Top band (Chunk 5 redesign): selected-channel filter editor first.
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(80.f, 34.f), module, CrossfireExpander::SEL_CHANNEL_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(200.f, 34.f), module, CrossfireExpander::SEL_FILTER_TYPE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(320.f, 34.f), module, CrossfireExpander::SEL_FILTER_RESONANCE_PARAM));
		addParam(createParamCentered<CKSS>(Vec(440.f, 34.f), module, CrossfireExpander::SEL_PHASE_INVERT_PARAM));

		for (int c = 0; c < CrossfireExpander::CHANNELS; c++) {
			float x = 75.f + c * 110.f;
			addInput(createInputCentered<PJ301MPort>(Vec(x - 25.f, 84.f), module, CrossfireExpander::chInputId(c, CrossfireExpander::CH_A_IN)));
			addInput(createInputCentered<PJ301MPort>(Vec(x + 25.f, 84.f), module, CrossfireExpander::chInputId(c, CrossfireExpander::CH_B_IN)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 118.f), module, CrossfireExpander::chParamId(c, CrossfireExpander::CH_CROSSFADE)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 150.f), module, CrossfireExpander::chParamId(c, CrossfireExpander::CH_GAIN)));
			addParam(createParamCentered<CKSS>(Vec(x - 14.f, 176.f), module, CrossfireExpander::chParamId(c, CrossfireExpander::CH_MUTE)));
			addParam(createParamCentered<CKSS>(Vec(x + 14.f, 176.f), module, CrossfireExpander::chParamId(c, CrossfireExpander::CH_SOLO)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 202.f), module, CrossfireExpander::chParamId(c, CrossfireExpander::CH_PAN)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(x, 234.f), module, CrossfireExpander::chParamId(c, CrossfireExpander::CH_FILTER_CUTOFF)));
			const int cvModes[3] = {CrossfireExpander::CH_XFADE_CV_MODE, CrossfireExpander::CH_PAN_CV_MODE, CrossfireExpander::CH_FILTER_CV_MODE};
			const int cvAmts[3] = {CrossfireExpander::CH_XFADE_CV_AMOUNT, CrossfireExpander::CH_PAN_CV_AMOUNT, CrossfireExpander::CH_FILTER_CV_AMOUNT};
			const int cvIns[3] = {CrossfireExpander::CH_XFADE_CV, CrossfireExpander::CH_PAN_CV, CrossfireExpander::CH_FILTER_CV};
			for (int t = 0; t < 3; t++) {
				float y = 262.f + t * 26.f;
				addInput(createInputCentered<PJ301MPort>(Vec(x, y), module, CrossfireExpander::chInputId(c, cvIns[t])));
				addParam(createParamCentered<CKSSThree>(Vec(x - 33.f, y), module, CrossfireExpander::chParamId(c, cvModes[t])));
				addParam(createParamCentered<RoundBlackKnob>(Vec(x + 33.f, y), module, CrossfireExpander::chParamId(c, cvAmts[t])));
			}
			addOutput(createOutputCentered<PJ301MPort>(Vec(x, 348.f), module, CrossfireExpander::CH9_DIRECT_OUT + c));
		}

		// Selected-channel editor moved to the top band above (Chunk 5 redesign).
	}

	void withHistory(CrossfireExpander* m, std::function<void()> fn) {
		json_t* oldJ = m->toJson();
		fn();
		history::ModuleChange* h = new history::ModuleChange;
		h->moduleId = m->id;
		h->oldModuleJ = oldJ;
		h->newModuleJ = m->toJson();
		APP->history->push(h);
	}

	void step() override {
		ModuleWidget::step();
		if (auto* m = dynamic_cast<CrossfireExpander*>(module)) {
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
		}
	}

	void appendContextMenu(Menu* menu) override {
		CrossfireExpander* m = dynamic_cast<CrossfireExpander*>(module);
		if (!m)
			return;

		menu->addChild(new MenuSeparator);
		{
			int selChannel = m->selectedChannel();
		struct CfExpNameField : ui::TextField {
			CrossfireExpander* module = nullptr;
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
			CfExpNameField* nameField = new CfExpNameField;
			nameField->box.size.x = 220.f;
			nameField->module = m;
			nameField->channel = selChannel;
			nameField->text = m->channelNames[selChannel];
			nameField->placeholder = string::f("Rename Channel %d", m->spokenChannel(selChannel));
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
				for (int c = 0; c < CrossfireExpander::CHANNELS; c++)
					m->applyChannelClipboard(c, snap);
			});
		}));
		menu->addChild(createMenuItem("Reset selected channel to defaults", "", [=]() {
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				int sel = m->selectedChannel();
				CrossfireExpander::ChannelClipboard d;
				d.has = true;
				d.mute = true;
				m->applyChannelClipboard(sel, d);
			});
		}));
		menu->addChild(createMenuItem("Reset all channels to defaults", "", [=]() {
			withHistory(m, [=]() {
				std::lock_guard<std::recursive_mutex> lock(m->dataMutex);
				CrossfireExpander::ChannelClipboard d;
				d.has = true;
				d.mute = true;
				for (int c = 0; c < CrossfireExpander::CHANNELS; c++)
					m->applyChannelClipboard(c, d);
			});
		}));
		menu->addChild(createMenuItem("Reset expander to defaults", "", [=]() {
			withHistory(m, [=]() { m->resetExpanderDefaults(); });
		}));
	}
};

Model* modelCrossfireExpander = createModel<CrossfireExpander, CrossfireExpanderWidget>("CrossfireExpander");
