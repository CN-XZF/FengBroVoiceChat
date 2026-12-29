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
	// Reuse two banks of CPU state. DirectML owns its output placement.
	std::vector< Ort::Value > results;
	bool reuse;
	// Keep recurrent state on the selected DML session between audio frames.
	// The DML allocator's logical device is 0 even for a nonzero DXGI adapter.
	bool deviceState = false;
	bool stateOnGpu  = false;
	std::vector< Ort::Value > runStep() {
		if (deviceState) {
			try {
				Ort::IoBinding io(session);
				auto host = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
				Ort::MemoryInfo gpu("DML", OrtDeviceAllocator, 0, OrtMemTypeDefault);
				for (size_t k = 0; k < inputs.size(); k++)
					io.BindInput(inputNames[k], inputs[k]);
				for (size_t k = 0; k < 19; k++)
					io.BindOutput(outputs[k], k < 3 ? host : gpu);
				io.SynchronizeInputs();
				session.Run(Ort::RunOptions{ nullptr }, io);
				io.SynchronizeOutputs();
				auto out = io.GetOutputValues();
				if (out.size() != 19)
					throw std::runtime_error("Incomplete PureVox result");
				stateOnGpu = true;
				for (size_t k = 3; k < 19; k++)
					stateOnGpu &= out[k].GetTensorMemoryInfo().GetDeviceType() == OrtMemoryInfoDeviceType_GPU;
				return out;
			} catch (const Ort::Exception &) {
				// Older drivers may lack device binding. Keep the same DirectML EP.
				deviceState = false;
				stateOnGpu  = false;
			}
		}
		return session.Run(Ort::RunOptions{ nullptr }, inputNames.data(), inputs.data(), inputs.size(), outputs, 19);
	}

	std::vector< const char * > inputNames;
	static constexpr const char *outputs[] = { "out_re", "out_im", "vad",  "ns0",  "ns1", "ns2", "ns3",
											   "ns4",    "ns5",    "ns6",  "ns7",  "ns8", "ns9", "ns10",
											   "ns11",   "ns12",   "ns13", "ns14", "ns15" };
	static constexpr const char *states[]  = { "s0", "s1", "s2",  "s3",  "s4",  "s5",  "s6",  "s7",
                                              "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15" };
	size_t offset                          = 0;

public:
	PureVox(Ort::Session &step, const Ort::MemoryInfo &mem, const float *voice, bool gpu)
		: session(step), reuse(!gpu), deviceState(gpu) {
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
	bool resident() const { return stateOnGpu; }
	void reset() {
		previous.fill(0);
		tail.fill(0);
		for (size_t i = offset; i < inputs.size(); i++) {
			// A DirectML tensor is an opaque resource, never a writable CPU pointer.
			if (inputs[i].GetTensorMemoryInfo().GetDeviceType() != OrtMemoryInfoDeviceType_CPU) {
				Ort::AllocatorWithDefaultOptions alloc;
				auto shape = session.GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetShape();
				inputs[i]  = Ort::Value::CreateTensor< float >(alloc, shape.data(), shape.size());
			}
			std::fill_n(inputs[i].GetTensorMutableData< float >(),
						inputs[i].GetTensorTypeAndShapeInfo().GetElementCount(), 0.f);
		}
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
		if (results.empty()) {
			results = runStep();
			for (size_t k = 0; k < 2; ++k) {
				const auto info = results[k].GetTensorTypeAndShapeInfo();
				if (info.GetElementCount() != 481 || info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
					throw std::runtime_error("Invalid PureVox spectrum");
			}
			for (size_t k = 0; k < 16 && reuse; ++k) {
				const auto info = results[k + 3].GetTensorTypeAndShapeInfo();
				reuse = info.GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
						&& info.GetShape() == inputs[offset + k].GetTensorTypeAndShapeInfo().GetShape();
			}
		} else {
			session.Run(Ort::RunOptions{ nullptr }, inputNames.data(), inputs.data(), inputs.size(), outputs,
						results.data(), results.size());
		}
		for (size_t k = 0; k < 16; k++)
			std::swap(inputs[offset + k], results[k + 3]);
		const float *r = results[0].GetTensorData< float >(), *q = results[1].GetTensorData< float >();
		frame[0]   = r[0];
		frame[959] = r[480];
		for (size_t k = 1; k < 480; k++) {
			frame[2 * k - 1] = r[k];
			frame[2 * k]     = q[k];
		}
		if (!reuse)
			results.clear();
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
