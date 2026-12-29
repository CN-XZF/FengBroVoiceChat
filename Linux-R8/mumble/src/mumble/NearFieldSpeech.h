// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <algorithm>
#include <cmath>

namespace NearFieldSpeech {
inline int mode(int value) {
	return value >= 1 && value <= 5 ? value : 0;
}

inline float threshold(int strength, bool speaking) {
	return -42.0f + 4.0f * strength - (speaking ? 4.0f : 0.0f);
}

// The usual VAD must also pass. Never open a closed microphone on hold alone.
inline bool gate(int strength, float cleanDb, bool detected, bool speaking, int hold, int &elapsed) {
	if (detected && cleanDb >= threshold(strength, speaking)) {
		elapsed = 0;
		return true;
	}
	elapsed = std::min(elapsed + 1, 18);
	return speaking && elapsed < std::min(hold, 18);
}

class Presence {
	float previous = 0, high = 0, z1 = 0, z2 = 0;

public:
	void process(short *samples, int count) {
		// 48 kHz mono. One-pole 90 Hz high pass followed by a 3 kHz
		// peaking EQ (+2.5 dB, Q 0.9), transposed direct form II.
		for (int i = 0; i < count; ++i) {
			const float x = samples[i];
			high          = 0.988288f * high + 0.994144f * (x - previous);
			previous      = x;
			const float y = 1.05185617f * high + z1;
			z1            = 1.56046805f * (y - high) + z2;
			z2            = 0.63718228f * high - 0.68903845f * y;
			// Soft knee for loud consonants, unity gain below the knee.
			const float excess = std::abs(y) - 28000.0f;
			const float out    = excess > 0 ? std::copysign(28000.0f + 4767.0f * excess / (4767.0f + excess), y) : y;
			samples[i]         = static_cast< short >(out);
		}
		if (std::abs(high) < 1e-15f && std::abs(z1) < 1e-15f && std::abs(z2) < 1e-15f)
			high = z1 = z2 = 0;
	}
};
} // namespace NearFieldSpeech
