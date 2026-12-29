#pragma once
#include <algorithm>
#include <cmath>

namespace NearFieldSpeech {
inline constexpr int adaptiveMode = 4;

// One instance per capture stream. Input is in dBFS, with AGC gain removed.
// This is an activation gate, not speaker identification or source separation.
struct AdaptiveGate {
	float noise = -60.f;
	float voice = -23.f;
	float prior = -96.f;
	int hold = 0;
	int quiet = 0;
	bool active = false;

	float threshold() const {
		return std::clamp(std::max(noise + 10.f, voice - 9.5f), -38.f, -24.f);
	}

	bool process(float db, bool detected, int maxHold) {
		if (!std::isfinite(db)) {
			*this = {};
			return false;
		}
		db = std::clamp(db, -96.f, 0.f);
		const float open = threshold();
		// A softer release threshold protects trailing syllables. Never let a
		// lower threshold or the hold timer initiate a transmission.
		const bool voiced = detected && db >= (active ? open - 6.f : open);
		if (voiced) {
			// Only learn from two consecutive speech frames, so an isolated
			// transient cannot raise the gate. The first frame passes at once.
			const float pair = std::min(prior, db);
			if (pair > voice)
				voice += 0.30f * (std::min(pair, -14.f) - voice);
			prior = db;
			quiet = hold = 0;
			active = true;
		} else {
			prior = -96.f;
			if (active && ++hold >= std::clamp(maxHold, 0, 12))
				active = false;
			if (!active && !detected) {
				const float sample = std::clamp(db, -65.f, -36.f);
				noise += (sample > noise ? 0.035f : 0.075f) * (sample - noise);
			}
			quiet = std::min(quiet + 1, 100);
		}
		// Gradually recover from a loud utterance. The threshold also relaxes
		// if the speaker steps away, without needing an explicit reset.
		voice = std::max(-30.f, voice - (quiet == 100 ? 0.035f : 0.003f));
		return active;
	}
};
}
