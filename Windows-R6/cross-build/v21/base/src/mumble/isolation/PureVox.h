// PureVox V4 ONNX adapter, see bundled Apache 2.0 license and model card.
// The caller owns both the ORT session and the worker thread.
#pragma once
#include "ort/onnxruntime_cxx_api.h"
#include "smallft.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

class PureVox {
	struct Transform {
		drft_lookup plan{};
		Transform() { mumble_drft_init(&plan, 960); }
		~Transform() { mumble_drft_clear(&plan); }
		Transform(const Transform &) = delete;
		Transform &operator=(const Transform &) = delete;
	} transform;
	Ort::Session &session;
	std::array< float, 960 > window{}, frame{};
	std::array< float, 480 > previous{}, tail{};
	std::array< float, 481 > re{}, im{};
	std::array< float, 128 > embedding{};
	float valid = 0;
	std::vector< Ort::Value > inputs;
	std::vector< const char * > inputNames;
	static constexpr const char *outputs[] = { "out_re", "out_im", "vad",  "ns0",  "ns1", "ns2", "ns3",
											   "ns4",    "ns5",    "ns6",  "ns7",  "ns8", "ns9", "ns10",
											   "ns11",   "ns12",   "ns13", "ns14", "ns15" };
	static constexpr const char *states[]  = { "s0", "s1", "s2",  "s3",  "s4",  "s5",  "s6",  "s7",
                                              "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15" };
	size_t offset                          = 0;

public:
	PureVox(Ort::Session &step, const Ort::MemoryInfo &mem, const float *voice) : session(step) {
		for (size_t i = 0; i < window.size(); i++)
			window[i] = std::sin(3.141592653589793 * double(i) / 960.);
		auto add = [&](const char *name, float *data, size_t count, std::initializer_list< int64_t > shape) {
			inputNames.push_back(name);
			inputs.emplace_back(Ort::Value::CreateTensor< float >(mem, data, count, shape.begin(), shape.size()));
		};
		add("spec_re", re.data(), 481, { 1, 481 });
		add("spec_im", im.data(), 481, { 1, 481 });
		if (voice) {
			float norm = 0;
			for (size_t i = 0; i < 128; i++)
				norm += voice[i] * voice[i];
			if (!(norm > 1e-12f) || !std::isfinite(norm))
				throw std::runtime_error("Invalid PureVox embedding");
			for (size_t i = 0; i < 128; i++)
				embedding[i] = voice[i] / std::sqrt(norm);
			valid = 1;
			add("spk_emb", embedding.data(), 128, { 1, 128 });
			add("spk_valid", &valid, 1, { 1 });
		}
		offset = inputs.size();
		if (session.GetInputCount() != offset + 16 || session.GetOutputCount() != 19)
			throw std::runtime_error("Wrong PureVox V4 graph");
		Ort::AllocatorWithDefaultOptions allocator;
		for (size_t i = 0; i < 16; i++) {
			auto shape = session.GetInputTypeInfo(offset + i).GetTensorTypeAndShapeInfo().GetShape();
			inputNames.push_back(states[i]);
			inputs.emplace_back(Ort::Value::CreateTensor< float >(allocator, shape.data(), shape.size()));
		}
		reset();
	}
	void reset() {
		previous.fill(0);
		tail.fill(0);
		for (size_t i = offset; i < inputs.size(); i++)
			std::fill_n(inputs[i].GetTensorMutableData< float >(),
						inputs[i].GetTensorTypeAndShapeInfo().GetElementCount(), 0.f);
	}
	// 48 kHz complex STFT: periodic sqrt-Hann, 20 ms window and 10 ms step.
	void process(const short *input, short *output) {
		for (size_t i = 0; i < 480; i++) {
			frame[i]       = previous[i] * window[i];
			previous[i]    = input[i] / 32768.f;
			frame[i + 480] = previous[i] * window[i + 480];
		}
		mumble_drft_forward(&transform.plan, frame.data());
		re[0]   = frame[0];
		re[480] = frame[959];
		for (size_t k = 1; k < 480; k++) {
			re[k] = frame[2 * k - 1];
			im[k] = frame[2 * k];
		}
		auto y = session.Run(Ort::RunOptions{ nullptr }, inputNames.data(), inputs.data(), inputs.size(), outputs, 19);
		if (y[0].GetTensorTypeAndShapeInfo().GetElementCount() != 481
			|| y[1].GetTensorTypeAndShapeInfo().GetElementCount() != 481)
			throw std::runtime_error("Invalid PureVox spectrum");
		for (size_t k = 0; k < 16; k++)
			inputs[offset + k] = std::move(y[k + 3]);
		const float *r = y[0].GetTensorData< float >(), *q = y[1].GetTensorData< float >();
		frame[0]   = r[0];
		frame[959] = r[480];
		for (size_t k = 1; k < 480; k++) {
			frame[2 * k - 1] = r[k];
			frame[2 * k]     = q[k];
		}
		mumble_drft_backward(&transform.plan, frame.data());
		for (size_t i = 0; i < 480; i++) {
			float x = tail[i] + frame[i] * window[i] / 960.f;
			tail[i] = frame[480 + i] * window[480 + i] / 960.f;
			if (!std::isfinite(x))
				throw std::runtime_error("Invalid PureVox sample");
			if (std::abs(x) > .98f)
				x = std::copysign(.98f + .02f * std::tanh((std::abs(x) - .98f) / .02f), x);
			output[i] = static_cast< short >(std::clamp(x * 32768.f, -32768.f, 32767.f));
		}
	}
};
