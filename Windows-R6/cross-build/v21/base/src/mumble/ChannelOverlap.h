#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// Receiver-side only. At 2 kHz keep 40 ms of evidence plus 200 ms of possible skew.
// Both a stable relative delay and a quieter copy are required before attenuating.
class ChannelOverlap {
	static constexpr int window = 80, delay = 400, size = window + delay;
	struct Track {
		unsigned id = 0, reference = 0;
		int lag = 0, valid = 0, confirmations = 0;
		float gain = 1, begin = 1;
		std::array< float, size > data{};
		std::array< float, 20 > block{};
	};

public:
	struct Input {
		float pcm[size][8]{};
		unsigned channels = 0, valid = 0, padding[2]{};
	};
	using Result = std::array< unsigned, 8 >;
	struct Backend {
		virtual ~Backend() = default;
		// Return only the previous 10 ms decision. A zero ticket starts a new stream.
		virtual bool exchange(const Input &input, std::uint64_t &ticket, Result &previous) = 0;
	};

private:
	std::uint64_t ticket = 0;
	std::array< Track, 8 > tracks{};
	unsigned phase = 0, since = 0;
	std::array< float, 8 > sums{};
	unsigned samples = 0, rate = 0, count = 0;
	static float power(const float *p, int n) {
		float e = 0;
		for (int i = 0; i < n; i++)
			e += p[i] * p[i];
		return e;
	}
	static float match(const float *x, const float *y, float xx, float yy, float threshold) {
		if (yy < xx * 3.16f)
			return 0;
		// A sparse check rejects unrelated signals before the full dot product.
		float u = 0, v = 0, c = 0;
		for (int i = 2; i < window; i += 8) {
			u += x[i] * x[i];
			v += y[i] * y[i];
			c += x[i] * y[i];
		}
		if (c * c < .12f * u * v)
			return 0;
		float xy = 0;
		for (int i = 0; i < window; i++)
			xy += x[i] * y[i];
		if (xy * xy < threshold * xx * yy)
			return 0;
		// Check only the most recent 10 ms for new independent speech.
		float sx = 0, sy = 0, d = 0;
		for (int i = window - 20; i < window; i++) {
			sx += x[i] * x[i];
			sy += y[i] * y[i];
			d += x[i] * y[i];
		}
		if (sx * 2 > sy || d * d < .45f * sx * sy)
			return 0;
		return xy * xy / (xx * yy);
	}
	void evaluate(Track &a) {
		const auto *x = a.data.data() + delay;
		float energy  = power(x, window);
		if (a.valid < window || energy <= window * 1e-7f) {
			confirm(a, 0, 0, 0);
			return;
		}
		unsigned winner = 0;
		int lag         = 0;
		float best      = .60f;
		// Check a known alignment first. Most copies have a stable delay.
		for (unsigned k = 0; k < count && a.reference; k++) {
			const auto &b = tracks[k];
			if (b.id != a.reference)
				continue;
			auto y     = b.data.data() + delay - a.lag;
			auto score = match(x, y, energy, power(y, window), .54f);
			if (score > 0) {
				confirm(a, b.id, a.lag, score);
				return;
			}
		}
		for (unsigned k = 0; k < count; k++) {
			const auto &b = tracks[k];
			if (&a == &b)
				continue;
			auto y  = b.data.data() + delay;
			float e = power(y, window);
			for (int l = 0; l <= b.valid - window; l++) {
				if (l) {
					--y;
					e += y[0] * y[0] - y[window] * y[window];
				}
				if (e < energy * 3.16f)
					continue;
				float score = match(x, y, energy, e, best);
				if (score > best) {
					best   = score;
					winner = b.id;
					lag    = l;
				}
			}
		}
		confirm(a, winner, lag, best);
	}
	static void confirm(Track &a, unsigned winner, int lag, float score) {
		bool stable     = winner && winner == a.reference && std::abs(a.lag - lag) <= 2;
		a.confirmations = winner ? (stable || score >= .86f ? 2 : 1) : 0;
		a.reference     = winner;
		a.lag           = lag;
	}

public:
	struct Source {
		unsigned id;
		const float *pcm;
		bool stereo;
	};
	// Input must be sorted by unique session id. Mixing is never delayed.
	void process(const Source *sources, unsigned n, unsigned frames, unsigned hz, Backend *gpu = nullptr) {
		if (n < 2 || n > tracks.size() || hz < 8000 || hz > 192000) {
			if (count)
				*this = ChannelOverlap{};
			return;
		}
		bool changed = n != count || rate != hz;
		for (unsigned j = 0; j < n; j++)
			changed |= tracks[j].id != sources[j].id;
		if (changed) {
			*this = ChannelOverlap{};
			count = n;
			rate  = hz;
			for (unsigned j = 0; j < n; j++)
				tracks[j].id = sources[j].id;
		}
		for (unsigned i = 0; i < frames; i++) {
			if (hz == 48000 && !phase && frames - i >= 24) {
				for (unsigned j = 0; j < n; j++) {
					const auto &s = sources[j];
					const auto *a = s.pcm + (s.stereo ? 2 * i : i);
					float lanes[4]{};
					for (int k = 0; k < (s.stereo ? 48 : 24); k += 4)
						for (int l = 0; l < 4; l++)
							lanes[l] += a[k + l];
					tracks[j].block[since] = (lanes[0] + lanes[1] + lanes[2] + lanes[3]) / (s.stereo ? 48.f : 24.f);
				}
				i += 23;
			} else {
				for (unsigned j = 0; j < n; j++) {
					const auto &s = sources[j];
					sums[j] += s.stereo ? .5f * (s.pcm[2 * i] + s.pcm[2 * i + 1]) : s.pcm[i];
				}
				samples++;
				phase += 2000;
				if (phase < hz)
					continue;
				phase -= hz;
				for (unsigned j = 0; j < n; j++) {
					tracks[j].block[since] = sums[j] / float(samples);
					sums[j]                = 0;
				}
				samples = 0;
			}
			if (++since == 20) {
				since = 0;
				for (unsigned j = 0; j < n; j++) {
					auto &t = tracks[j];
					auto &v = t.data;
					std::move(v.begin() + 20, v.end(), v.begin());
					std::copy(t.block.begin(), t.block.end(), v.end() - 20);
					t.valid = std::min(size, t.valid + 20);
				}
				bool handled = false;
				if (gpu && tracks[0].valid >= window) {
					Input input;
					input.channels = n;
					input.valid    = static_cast< unsigned >(tracks[0].valid);
					for (unsigned j = 0; j < n; ++j)
						for (int k = 0; k < size; k++)
							input.pcm[k][j] = tracks[j].data[k];
					Result result{};
					handled = gpu->exchange(input, ticket, result);
					if (handled)
						for (unsigned j = 0; j < n; j++) {
							unsigned key = result[j], index = (key >> 9) & 7u;
							int lag          = int(key & 511u);
							const bool match = key && index < n && index != j && lag <= delay;
							confirm(tracks[j], match ? tracks[index].id : 0, match ? lag : 0,
									float(key >> 12) / 1048575.f);
						}
				}
				if (!handled)
					for (unsigned j = 0; j < n; j++)
						evaluate(tracks[j]);
			}
		}
		for (unsigned j = 0; j < n; j++) {
			auto &t          = tracks[j];
			const float goal = t.confirmations >= 2 ? .065f : 1.f;
			const float step = std::min(1.f, float(frames) * 100.f / float(hz));
			t.begin          = t.gain;
			t.gain += (goal - t.gain) * step;
		}
	}
	float previous(unsigned id) const {
		for (unsigned j = 0; j < count; j++)
			if (tracks[j].id == id)
				return tracks[j].begin;
		return 1.f;
	}
	float gain(unsigned id) const {
		for (unsigned j = 0; j < count; j++)
			if (tracks[j].id == id)
				return tracks[j].gain;
		return 1.f;
	}
};
