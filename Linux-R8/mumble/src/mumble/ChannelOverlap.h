#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#if defined(_M_X64) || defined(__SSE2__)
#	include <emmintrin.h>
#endif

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
		return confirmScore(x, y, xx, yy, xy);
	}
	static float confirmScore(const float *x, const float *y, float xx, float yy, float xy) {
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
	// At most one sweep per reference. A pair of tracks uses the
	// running sum directly so that it needs no cache writes.
	void evaluate() {
		struct Search {
			unsigned winner = 0;
			int lag         = 0;
			float best = .60f, energy = 0;
			bool pending = false;
		};
		std::array< Search, 8 > search{};
		unsigned pending = 0;
		for (unsigned i = 0; i < count; i++) {
			auto &a       = tracks[i];
			auto &s       = search[i];
			if (a.valid < window)
				continue;
			const auto *x = a.data.data() + delay;
			s.energy      = power(x, window);
			if (s.energy <= window * 1e-7f) {
				confirm(a, 0, 0, 0);
				continue;
			}
			if (a.reference) {
				for (unsigned j = 0; j < count; j++) {
					const auto &b = tracks[j];
					if (b.id != a.reference || b.valid < window + a.lag)
						continue;
					auto y     = b.data.data() + delay - a.lag;
					auto score = match(x, y, s.energy, power(y, window), .54f);
					if (score > 0)
						s.winner = b.id;
					break;
				}
			}
			if (s.winner)
				confirm(a, s.winner, a.lag, .54f);
			else {
				s.pending = true;
				pending++;
			}
		}
		if (!pending)
			return;
		std::array< float, delay + 1 > energy;
		for (unsigned j = 0; j < count; j++) {
			const auto &b        = tracks[j];
			auto y               = b.data.data() + delay;
			const int last       = b.valid - window;
			const unsigned users = pending - unsigned(search[j].pending);
			if (!users || last < 0)
				continue;
			float peak = 0;
			if (users > 1) {
				float sum = power(y, window);
				for (int l = 0; l <= last; l++) {
					if (l)
						sum += y[-l] * y[-l] - y[window - l] * y[window - l];
					energy[size_t(l)] = sum;
					peak              = std::max(peak, sum);
				}
			}
			for (unsigned i = 0; i < count; i++) {
				auto &s = search[i];
				if (i == j || !s.pending || (users > 1 && peak < s.energy * 3.16f))
					continue;
				auto x  = tracks[i].data.data() + delay;
				float e = users == 1 ? power(y, window) : 0;
				int l = 0;
#if defined(_M_X64) || defined(__SSE2__)
				// Each lane is a different lag. Preserve the scalar accumulation order within a lane.
				if (users > 1 && last >= 3) {
					float sparse = 0;
					for (int k = 2; k < window; k += 8)
						sparse += x[k] * x[k];
					const __m128 minEnergy = _mm_set1_ps(s.energy * 3.16f);
					const __m128 minSparse = _mm_set1_ps(.12f * sparse);
					for (; l + 3 <= last; l += 4) {
						// Ascending time corresponds to descending lag.
						const float *base = y - l - 3;
						const __m128 yy = _mm_shuffle_ps(_mm_loadu_ps(energy.data() + l),
														_mm_loadu_ps(energy.data() + l), _MM_SHUFFLE(0, 1, 2, 3));
						__m128 mask = _mm_cmpge_ps(yy, minEnergy);
						if (!_mm_movemask_ps(mask))
							continue;
						__m128 v = _mm_setzero_ps(), c = _mm_setzero_ps();
						for (int k = 2; k < window; k += 8) {
							const __m128 sample = _mm_loadu_ps(base + k);
							v = _mm_add_ps(v, _mm_mul_ps(sample, sample));
							c = _mm_add_ps(c, _mm_mul_ps(_mm_set1_ps(x[k]), sample));
						}
						mask = _mm_and_ps(mask, _mm_cmpge_ps(_mm_mul_ps(c, c), _mm_mul_ps(minSparse, v)));
						if (!_mm_movemask_ps(mask))
							continue;
						__m128 xy = _mm_setzero_ps();
						for (int k = 0; k < window; ++k)
							xy = _mm_add_ps(xy, _mm_mul_ps(_mm_set1_ps(x[k]), _mm_loadu_ps(base + k)));
						mask = _mm_and_ps(mask, _mm_cmpge_ps(_mm_mul_ps(xy, xy),
																	_mm_mul_ps(_mm_set1_ps(s.best * s.energy), yy)));
						const int bits = _mm_movemask_ps(mask);
						if (!bits)
							continue;
						float dots[4];
						_mm_storeu_ps(dots, xy);
						// Resolve ties in the same order as the original scan.
						for (int lane = 3; lane >= 0; --lane) {
							if (!(bits & (1 << lane)))
								continue;
							const int lag = l + 3 - lane;
							const float ref = energy[size_t(lag)], dot = dots[lane];
							if (dot * dot < s.best * s.energy * ref)
								continue;
							const float score = confirmScore(x, y - lag, s.energy, ref, dot);
							if (score > s.best) {
								s.best = score;
								s.winner = b.id;
								s.lag = lag;
							}
						}
					}
				}
#endif
				for (; l <= last; l++) {
					if (users > 1)
						e = energy[size_t(l)];
					else if (l)
						e += y[-l] * y[-l] - y[window - l] * y[window - l];
					if (e < s.energy * 3.16f)
						continue;
					float score = match(x, y - l, s.energy, e, s.best);
					if (score > s.best) {
						s.best   = score;
						s.winner = b.id;
						s.lag    = l;
					}
				}
			}
		}
		for (unsigned i = 0; i < count; i++) {
			const auto &s = search[i];
			if (s.pending)
				confirm(tracks[i], s.winner, s.lag, s.best);
		}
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
		if (changed && (!count || hz != rate)) {
			*this = ChannelOverlap{};
			count = n;
			rate = hz;
			for (unsigned j = 0; j < n; j++)
				tracks[j].id = sources[j].id;
		} else if (changed) {
			// A third talker joining or leaving must not erase 240 ms of
			// history for an unrelated, stable pair. Retain by session ID,
			// never by slot. GPU results are slot-indexed and must be retired.
			ticket = 0;
			for (unsigned j = 0; j < count; ++j) {
				bool kept = false, hasReference = false;
				for (unsigned k = 0; k < n; ++k) {
					kept |= tracks[j].id == sources[k].id;
					hasReference |= tracks[j].reference == sources[k].id;
				}
				if (!kept) {
					tracks[j] = {};
					sums[j] = 0;
				} else if (!hasReference && tracks[j].reference) {
					confirm(tracks[j], 0, 0, 0);
					tracks[j].gain = tracks[j].begin = 1.f;
				}
			}
			for (unsigned j = 0; j < n; ++j) {
				unsigned slot = j;
				while (slot < tracks.size() && tracks[slot].id != sources[j].id)
					++slot;
				if (slot == tracks.size()) {
					slot = j;
					while (slot < tracks.size() && tracks[slot].id)
						++slot;
					if (slot == tracks.size()) {
						*this = ChannelOverlap{};
						return;
					}
					tracks[slot].id = sources[j].id;
					// Exclude an incomplete first 10 ms block from evidence.
					tracks[slot].valid = (since || phase) ? -20 : 0;
				}
				if (slot != j) {
					std::swap(tracks[slot], tracks[j]);
					std::swap(sums[slot], sums[j]);
				}
			}
			count = n;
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
				// The GPU input format has one shared valid length. Use the
				// per-track CPU matcher until all histories are equally long.
				bool ready = gpu && tracks[0].valid >= window;
				for (unsigned j = 1; ready && j < n; ++j)
					ready = tracks[j].valid == tracks[0].valid;
				if (ready) {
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
					evaluate();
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
