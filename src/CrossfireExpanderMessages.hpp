#pragma once

// Double-buffered expander messages between Crossfire (main, channels 1-8)
// and CrossfireExpander (channels 9-16). Each direction's buffers are owned
// by the receiving module: the main module allocates the ExpToMain pair in
// its rightExpander, and the expander allocates the MainToExp pair in its
// leftExpander. Writers fill the partner's producerMessage and request a
// flip; readers consume the consumerMessage (one sample of latency, per
// the Rack SDK pattern).

struct CrossfireExpToMainMsg {
	float mixL[8] = {};
	float mixR[8] = {};
	float stem[8] = {};
	bool anySolo = false;
};

struct CrossfireMainToExpMsg {
	bool anySolo = false;
	int curve = 0;
	int panLaw = 0;
	int signalMode = 0;
	// Channel-groups amendment: resolved per-expander-channel values.
	float groupGain[8] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
	bool groupMuted[8] = {};
	bool groupSolo[8] = {};
};
