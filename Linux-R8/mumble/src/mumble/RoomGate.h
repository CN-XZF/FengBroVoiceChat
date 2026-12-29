#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// 48 kHz mono, 10 ms frames. Calibration takes place on the GUI thread
// using only per-frame input levels. No audio is retained by this gate.
namespace RoomGate {
inline constexpr int mode = 5;
inline constexpr int frames = 300;
using Levels = std::array<float, frames>;
struct Profile {
	int local = 0;
	int room = 0;
	bool valid() const {
		return local >= -36 && local <= -6 && room >= -90 && room <= -12 && local - room >= 6;
	}
	float open() const {
		if (!valid())
			return -33.f;
		const float l = static_cast<float>(local);
		return std::clamp(std::clamp(static_cast<float>(room) + 3.f, l - 11.f, l - 6.f), -38.f, -14.f);
	}
};
inline bool usable(Levels &a) {
	for (float db : a)
		if (!std::isfinite(db) || db < -120.f || db > 0.f)
			return false;
	std::sort(a.begin(), a.end());
	return a[298] < -1.f && a[285] - a[30] > 5.f && a[225] >= a[285] - 16.f;
}
inline Profile calibrate(Levels local, Levels room) {
	if (!usable(local) || !usable(room))
		return {};
	return {static_cast<int>(std::lround(local[285])), static_cast<int>(std::lround(room[297]))};
}
inline float inputDb(const short *data) {
	double energy = 1;
	for (int i = 0; i < 480; ++i)
		energy += data[i] * data[i];
	return std::max(-96.f, static_cast<float>(10. * std::log10(energy / (480. * 32768. * 32768.))));
}

// Short speech tails get hysteresis. We cap the time a quieter, unrelated
// talker can keep an existing transmission open without a fresh near peak.
struct Gate {
	int weak = 0;
	int tail = 0;
	bool active = false;
	bool process(const Profile &profile, float level, bool vad, int maxHold) {
		if (!std::isfinite(level) || !profile.valid()) {
			*this = {};
			return false;
		}
		const float open = profile.open();
		if (vad && level >= open) {
			active = true;
			tail = weak = 0;
		} else if (active) {
			++weak;
			if (vad && level >= open - 7.f && weak <= 5)
				tail = 0;
			else if (++tail >= std::clamp(maxHold, 0, 4))
				active = false;
		}
		return active;
	}
};
}
