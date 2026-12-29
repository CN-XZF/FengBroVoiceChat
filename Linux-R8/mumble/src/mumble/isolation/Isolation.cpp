// CPU and DirectML streaming for Nearfield, VoxLock and PureVox V4.
// Model contracts and attribution: see isolation/README.md and runtime notices.
#define ORT_API_MANUAL_INIT
#include "Isolation.h"
#include "ComputeDevice.h"
#include "PureVox.h"
#include "ort/onnxruntime_cxx_api.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using Samples        = std::vector< float >;
using Block          = std::array< short, 1920 >;
using Complex        = std::complex< float >;
constexpr float pi   = 3.14159265359f;
const char *models[]                 = { "",
                         "nearfield-v2.3.1.onnx",
                         "nearfield-v2.3-best.onnx",
                         "chunk_int8.onnx",
                         "voxpure_v4_blind_step.onnx",
                         "voxpure_v4_enrolled_step.onnx" };
constexpr const char *speakerEncoder = "voxpure_v4_speaker_encoder.onnx";
int blockSize(int mode) {
	return mode >= 4 ? 480 : mode == 3 ? 1920 : 960;
}
#ifdef _WIN32
const char *runtime = "onnxruntime.dll";
#else
const char *runtime = "libonnxruntime.so";
#endif
QString asset(const char *name) {
	return Isolation::directory() + QString::fromLatin1(name);
}

// Accept a short PCM file, never write a copy or persist embeddings.
Samples readVoice(const QString &path, int hz = 16000) {
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly) || f.size() > 8000000)
		return {};
	auto a = f.readAll();
	if (!a.startsWith("RIFF") || a.mid(8, 4) != "WAVE")
		return {};
	auto u16 = [&](int p) { return qFromLittleEndian< quint16 >(a.constData() + p); };
	auto u32 = [&](int p) { return qFromLittleEndian< quint32 >(a.constData() + p); };
	int rate = 0, channels = 0;
	for (int i = 12; i + 8 <= a.size();) {
		auto tag  = a.mid(i, 4);
		auto size = u32(i + 4);
		i += 8;
		if (size > static_cast< unsigned >(a.size() - i))
			return {};
		if (tag == "fmt " && size >= 16) {
			if (u16(i) != 1 || u16(i + 14) != 16 || u32(i + 4) < 16000 || u32(i + 4) > 96000 || u16(i + 2) < 1
				|| u16(i + 2) > 2)
				return {};
			channels = u16(i + 2);
			rate     = u32(i + 4);
		}
		if (tag == "data" && rate) {
			int n = size / (2 * channels);
			if (n < rate * 3)
				return {};
			const auto *aPtr = a.constData() + i;
			Samples out(3 * hz);
			double energy = 0;
			for (int j = 0; j < 3 * hz; ++j) {
				if (rate < hz) {
					double pos = j * double(rate) / hz;
					int k      = int(pos);
					float frac = float(pos - k);
					for (int ch = 0; ch < channels; ch++) {
						auto at = [&](int a) { return qFromLittleEndian< qint16 >(aPtr + 2 * (a * channels + ch)); };
						out[j] += (1 - frac) * at(k) + frac * at(std::min(k + 1, n - 1));
					}
					out[j] /= 32768.f * channels;
					energy += out[j] * out[j];
					continue;
				}
				const int first = int(j * double(rate) / hz), last = int((j + 1) * double(rate) / hz);
				for (int k = first * channels; k < last * channels; ++k)
					out[j] += qFromLittleEndian< qint16 >(a.constData() + i + k * 2);
				out[j] /= 32768.f * channels * (last - first);
				energy += out[j] * out[j];
			}
			if (energy > 3 * hz * 1.e-6)
				return out;
			return {};
		}
		i += size + (size & 1);
	}
	return {};
}
QLibrary &runtimeLibrary() {
	static QLibrary lib(asset(runtime));
	return lib;
}
void initialize() {
	static const bool ready = [] {
		auto &lib = runtimeLibrary();
		lib.setLoadHints(QLibrary::PreventUnloadHint);
		auto base = reinterpret_cast< decltype(&OrtGetApiBase) >(lib.resolve("OrtGetApiBase"));
		auto api  = base ? base()->GetApi(ORT_API_VERSION) : nullptr;
		if (!api)
			throw std::runtime_error("ONNX Runtime 1.24.4 unavailable");
		Ort::InitApi(api);
		return true;
	}();
	(void) ready;
}
struct Model {
	VoiceCompute::Adapter device{ -1, {}, 0 };
	QString profile;
	int assigned = 0;
	void verify(const Ort::Session &graph) {
		if (device.index < 0)
			return;
		int count = 0;
		for (const auto &part : graph.GetEpGraphAssignmentInfo()) {
			if (part.GetEpName() != "DmlExecutionProvider")
				continue;
			for (const auto &node : part.GetNodes()) {
				auto op = node.GetOperatorType();
				if (op.find("Memcpy") != 0 && op != "Shape" && op != "Identity" && op != "Constant")
					count++;
			}
		}
		if (!count)
			throw std::runtime_error("No DirectML compute nodes");
		assigned += count;
	}
	Ort::Session streaming(int mode, const QString &label) {
#ifdef _WIN32
		if (!profile.isEmpty())
			opts.EnableProfiling(QString(profile + label).toStdWString().c_str());
#else
		Q_UNUSED(label)
#endif
		auto graph = load(models[mode]);
		verify(graph);
		return graph;
	}
	QString report() {
		if (device.index < 0)
			return {};
		VoiceCompute::Trace counts;
		if (!profile.isEmpty()) {
			Ort::AllocatorWithDefaultOptions alloc;
			auto finish = [&](Ort::Session &graph) {
				auto file = graph.EndProfilingAllocated(alloc);
				QFile json(QString::fromUtf8(file.get()));
				if (json.open(QIODevice::ReadOnly) && json.size() < 64 * 1024 * 1024)
					counts.read(json.readAll());
			};
			finish(session);
			if (threeHops)
				finish(threeHops);
		}
		QString text = QStringLiteral("GPU %1 · %2\nDirectML 分配节点 %3，预热执行记录 GPU %4 / CPU %5（非占用率）\n")
						   .arg(device.index)
						   .arg(device.name)
						   .arg(assigned)
						   .arg(counts.gpu)
						   .arg(counts.cpu);
		if (pure)
			text += pure->resident() ? QStringLiteral("PureVox 流式状态保存在 GPU\n")
									 : QStringLiteral("PureVox 流式状态通过主存交换\n");
		if (!counts.gpu)
			text += QStringLiteral("未验证到 GPU 计算事件，请检查驱动或改用 CPU。\n");
		return text;
	}

	Ort::Env env{ ORT_LOGGING_LEVEL_ERROR, "FengBro" };
	Ort::SessionOptions opts;
	Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
	Ort::Session session{ nullptr }, threeHops{ nullptr };
	std::vector< Ort::Value > voice;
	int look;
	std::unique_ptr< PureVox > pure;
	// 20 ms at 16 kHz spans 2.5 hops. Carry 64 samples every other call.
	int carry = 0;
	std::array< float, 64 > remainder{};
	// Only Nearfield and VoxLock use these. Reuse returned recurrent tensors directly.
	Ort::Value h{ nullptr }, c{ nullptr };
	std::array< float, 512 > win{}, ola{};
	std::array< float, 1024 > audio{};
	std::vector< std::array< float, 514 > > history;
	size_t cursor = 0;
	std::array< unsigned short, 512 > reversed{};
	std::array< Complex, 256 > roots{};
	std::array< float, 63 > fir{};
	Samples down, up;
	Ort::Session load(const char *name) {
#ifdef _WIN32
		return Ort::Session(env, asset(name).toStdWString().c_str(), opts);
#else
		return Ort::Session(env, asset(name).toStdString().c_str(), opts);
#endif
	}
	Ort::Value tensor(float *p, size_t n, std::initializer_list< int64_t > shape) {
		return Ort::Value::CreateTensor< float >(mem, p, n, shape.begin(), shape.size());
	}
	Model(int mode, const QString &ref, bool gpu = false, int adapter = -1, QString trace = {})
		: profile(std::move(trace)), look(mode == 1 ? 2 : mode == 2 ? 6 : 0) {
		env.DisableTelemetryEvents();
		if (gpu) {
#ifdef _WIN32
			// DirectML requires sequential execution and memory patterns disabled.
			static QLibrary direct(asset("DirectML.dll"));
			static const bool loaded = direct.load();
			if (!loaded)
				throw std::runtime_error("DirectML unavailable");
			using Append = OrtStatus *(ORT_API_CALL *) (OrtSessionOptions *, int);
			auto append =
				reinterpret_cast< Append >(runtimeLibrary().resolve("OrtSessionOptionsAppendExecutionProvider_DML"));
			if (!append)
				throw std::runtime_error("Missing DirectML provider");
			opts.DisableMemPattern();
			opts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
			device = VoiceCompute::select(VoiceCompute::devices(), adapter);
			if (device.index < 0)
				throw std::runtime_error("Selected GPU is unavailable");
			opts.AddConfigEntry("session.record_ep_graph_assignment_info", "1");
			Ort::ThrowOnError(append(opts, device.index));
#else
			throw std::runtime_error("DirectML requires Windows");
#endif
		}
		opts.SetIntraOpNumThreads(1);
		opts.SetInterOpNumThreads(1);
		opts.AddConfigEntry("session.intra_op.allow_spinning", "0");
		opts.AddConfigEntry("session.inter_op.allow_spinning", "0");
		if (mode >= 4) {
			// Finish enrollment before loading the streaming graph so the sessions never overlap.
			std::array< float, 128 > embedding{};
			if (mode == 5) {
				auto sample = readVoice(ref, 48000);
				if (sample.size() != 144000)
					throw std::runtime_error("Invalid voice reference");
				// Enrollment runs once on CPU. Only the streaming model uses the selected accelerator.
				Ort::SessionOptions cpu;
				cpu.SetIntraOpNumThreads(1);
				cpu.SetInterOpNumThreads(1);
				cpu.DisableCpuMemArena();
#ifdef _WIN32
				Ort::Session encoder(env, asset(speakerEncoder).toStdWString().c_str(), cpu);
#else
				Ort::Session encoder(env, asset(speakerEncoder).toStdString().c_str(), cpu);
#endif
				auto v         = tensor(sample.data(), sample.size(), { 1, 144000 });
				const char *in = "wav_48k", *out = "spk_emb";
				auto y = encoder.Run(Ort::RunOptions{ nullptr }, &in, &v, 1, &out, 1);
				if (y[0].GetTensorTypeAndShapeInfo().GetElementCount() != 128)
					throw std::runtime_error("Wrong PureVox voice model");
				std::copy_n(y[0].GetTensorData< float >(), embedding.size(), embedding.begin());
			}
			session = streaming(mode, QStringLiteral("/main"));
			pure    = std::make_unique< PureVox >(session, mem, mode == 5 ? embedding.data() : nullptr, gpu);
			return;
		}
		if (!look) {
			auto sample = readVoice(ref);
			if (sample.empty())
				throw std::runtime_error("Invalid reference WAV");
			// Enrollment is a single pass. Avoid retaining an arena with the voice tensors.
			opts.DisableCpuMemArena();
			auto enroll = load("enroll.onnx");
			opts.EnableCpuMemArena();
			auto in          = tensor(sample.data(), sample.size(), { 1, 48000 });
			const char *name = "enroll", *outputs[] = { "enroll_n", "k", "v" };
			voice = enroll.Run(Ort::RunOptions{ nullptr }, &name, &in, 1, outputs, 3);
		}
		session = streaming(mode, QStringLiteral("/main"));
		// DirectML can rebuild its execution plan on every change of the frame dimension.
		// Keep the two alternating sizes on independent sessions, sharing the recurrent state.
		if (look && gpu) {
			try {
				threeHops = streaming(mode, QStringLiteral("/extra"));
			} catch (const Ort::Exception &) {
				qWarning("Nearfield: using a single DirectML session");
			}
		}
		Ort::AllocatorWithDefaultOptions allocator;
		auto initial = [&](std::initializer_list< int64_t > shape) {
			auto v = Ort::Value::CreateTensor< float >(allocator, shape.begin(), shape.size());
			std::fill_n(v.GetTensorMutableData< float >(), v.GetTensorTypeAndShapeInfo().GetElementCount(), 0.f);
			return v;
		};
		down.resize(60 + (look ? 960 : 1920));
		up.resize(20 + (look ? 320 : 640));
		history.resize(look);
		for (unsigned i = 1; i < 512; ++i)
			reversed[i] = static_cast< unsigned short >((reversed[i >> 1] >> 1) | ((i & 1) << 8));
		if (look)
			h = initial({ 4, 64, 128 });
		else {
			h = initial({ 6, 32, 256 });
			c = initial({ 6, 32, 256 });
		}
		for (int i = 0; i < 512; i++)
			win[i] = .5f - .5f * std::cos(2 * pi * i / 512);
		for (int i = 0; i < 256; i++)
			roots[i] = std::polar(1.f, -2 * pi * i / 512);
		for (int i = -31; i <= 31; i++)
			fir[i + 31] = (i ? std::sin(.30f * pi * i) / (pi * i) : .30f) * (.54f + .46f * std::cos(pi * i / 31));
	}
	void reset() {
		if (pure) {
			pure->reset();
			return;
		}
		carry = 0;
		remainder.fill(0);
		std::fill_n(h.GetTensorMutableData< float >(), look ? 32768 : 49152, 0.f);
		if (!look)
			std::fill_n(c.GetTensorMutableData< float >(), 49152, 0.f);
		cursor = 0;
		for (auto &frame : history)
			frame.fill(0.f);
		ola.fill(0);
		audio.fill(0);
		std::fill_n(down.begin(), 60, 0.f);
		std::fill_n(up.begin(), 20, 0.f);
	}
	void fft(std::array< Complex, 512 > &a, bool inverse) {
		for (int i = 1; i < 512; ++i)
			if (i < reversed[i])
				std::swap(a[i], a[reversed[i]]);
		for (int m = 1; m < 512; m *= 2)
			for (int i = 0; i < 512; i += 2 * m)
				for (int k = 0; k < m; k++) {
					auto w       = roots[k * (256 / m)];
					auto t       = a[i + k + m] * (inverse ? std::conj(w) : w);
					a[i + k + m] = a[i + k] - t;
					a[i + k] += t;
				}
	}
	// Variable hop count keeps the 384-sample STFT overlap across calls.
	void infer(float *out, int hops) {
		std::array< float, 3 * 514 > x, xd;
		std::vector< Ort::Value > y;
		if (look) {
			for (int j = 0; j < hops; j++) {
				std::array< Complex, 512 > a;
				for (int i = 0; i < 512; i++)
					a[i] = audio[j * 128 + i] * win[i];
				fft(a, false);
				auto &s = history[cursor];
				std::copy(s.begin(), s.end(), xd.begin() + 514 * j);
				cursor = (cursor + 1) % history.size();
				for (int i = 0; i < 257; i++) {
					s[2 * i]     = a[i].real();
					s[2 * i + 1] = a[i].imag();
				}
				std::copy(s.begin(), s.end(), x.begin() + 514 * j);
			}
			const char *in[] = { "x", "xd", "state" }, *names[] = { "y", "new_state" };
			Ort::Value v[] = { tensor(x.data(), size_t(hops) * 514, { hops, 257, 2 }),
							   tensor(xd.data(), size_t(hops) * 514, { hops, 257, 2 }), std::move(h) };
			auto &pipeline = (hops == 3 && threeHops) ? threeHops : session;
			y = pipeline.Run(Ort::RunOptions{ nullptr }, in, v, 3, names, 2);
		} else {
			const char *in[] = { "wav", "enroll_n", "k", "v", "h", "c" }, *names[] = { "frames", "h_out", "c_out" };
			Ort::Value v[] = { tensor(audio.data(), 1024, { 1, 1024 }),
							   std::move(voice[0]),
							   std::move(voice[1]),
							   std::move(voice[2]),
							   std::move(h),
							   std::move(c) };
			y              = session.Run(Ort::RunOptions{ nullptr }, in, v, 6, names, 3);
			for (int i = 0; i < 3; i++)
				voice[i] = std::move(v[i + 1]);
		}
		auto data = [&](int index, size_t n) {
			if (y[index].GetTensorTypeAndShapeInfo().GetElementCount() != n)
				throw std::runtime_error("Unexpected model dimensions");
			return y[index].GetTensorData< float >();
		};
		data(1, look ? 32768 : 49152);
		h = std::move(y[1]);
		if (!look) {
			data(2, 49152);
			c = std::move(y[2]);
		}
		auto p = data(0, look ? size_t(hops) * 514 : 2560);
		for (int j = 0; j < hops; j++) {
			if (look) {
				std::array< Complex, 512 > a;
				for (int i = 0; i <= 256; i++)
					a[i] = { p[514 * j + i * 2], p[514 * j + i * 2 + 1] };
				for (int i = 257; i < 512; i++)
					a[i] = std::conj(a[512 - i]);
				fft(a, true);
				for (int i = 0; i < 512; i++)
					ola[i] += a[i].real() * win[i] / 512.f;
			} else
				for (int i = 0; i < 512; i++)
					ola[i] -= .5f * p[512 * j + i];
			for (int i = 0; i < 128; i++)
				out[128 * j + i] = ola[i] / 1.5f;
			std::move(ola.begin() + 128, ola.end(), ola.begin());
			std::fill(ola.end() - 128, ola.end(), 0);
		}
		std::move(audio.begin() + hops * 128, audio.begin() + 384 + carry + (look ? 320 : 640), audio.begin());
	}
	Block run(const Block &b) {
		Block result{};
		if (pure) {
			pure->process(b.data(), result.data());
			return result;
		}
		// Decimate 3:1. Only every third FIR result reaches the 16 kHz model.
		const size_t count = look ? 320 : 640;
		for (size_t j = 0; j < 3 * count; ++j)
			down[60 + j] = b[j] / 32768.f;
		for (size_t j = 0; j < count; j++) {
			float sum = 0;
			for (size_t k = 0; k < 63; k++)
				sum += down[3 * j + k] * fir[k];
			audio[384 + size_t(carry) + j] = sum;
		}
		std::copy_n(down.begin() + 3 * count, 60, down.begin());
		float signal[640];
		if (look) {
			if (!carry) {
				std::copy(remainder.begin(), remainder.end(), signal);
				infer(signal + 64, 2);
				carry = 64;
			} else {
				infer(signal, 3);
				std::copy_n(signal + 320, 64, remainder.begin());
				carry = 0;
			}
		} else
			infer(signal, 5);
		// 1:3 interpolation. Skip inserted zeroes, preserving the tap order per phase.
		for (size_t j = 0; j < count; j++) {
			up[20 + j] = 3.f * signal[j];
			for (size_t phase = 0; phase < 3; phase++) {
				float v = 0;
				for (size_t k = 0; k < 21; k++)
					v += up[j + k] * fir[3 * k + 2 - phase];
				if (!std::isfinite(v))
					throw std::runtime_error("Invalid model output");
				result[3 * j + phase] = static_cast< short >(std::clamp(v * 32768.f, -32768.f, 32767.f));
			}
		}
		std::copy_n(up.begin() + count, 20, up.begin());
		return result;
	}
};
} // namespace
QString Isolation::directory() {
	return QCoreApplication::applicationDirPath() + QStringLiteral("/isolation/");
}
QString Isolation::check(int mode, const QString &reference, bool gpu) {
	if (!mode)
		return {};
	if (gpu) {
#ifdef _WIN32
		if (!QFileInfo(asset("DirectML.dll")).isFile())
			return QStringLiteral("缺少 DirectML.dll，请补齐组件或改用 CPU。");
#else
		return QStringLiteral("GPU 加速需要 Windows 和 DirectML，请改用 CPU。");
#endif
	}
	if (mode < 1 || mode > 5 || !QFileInfo(asset(runtime)).isFile() || !QFileInfo(asset(models[mode])).isFile()
		|| (mode == 5 && !QFileInfo(asset(speakerEncoder)).isFile())
		|| (mode == 3 && !QFileInfo(asset("enroll.onnx")).isFile()))
		return QStringLiteral("缺少 AI 组件，请检查程序旁的 isolation 文件夹。");
	if ((mode == 3 || mode == 5) && readVoice(reference, mode == 5 ? 48000 : 16000).empty())
		return QStringLiteral("请选择本人独声 WAV，至少 3 秒，16 位 PCM，16–96 kHz，单声道或双声道，最大 8 MB。");
	return {};
}

// Only the worker owns ORT sessions. Never wait for inference in process().
// Epoch changes invalidate in-flight audio across mute and server boundaries.
struct Isolation::Worker {
	std::mutex mu;
	std::condition_variable wake;
	Block input{};
	// A second slot buys one callback of grace without blocking capture.
	std::array< Block, 2 > output{}, pending{};
	std::array< std::uint64_t, 2 > completed{};
	int offset       = 0;
	unsigned session = 0, epoch = 0;
	std::uint64_t serial = 0, taken = 0;
	bool stop = false, active = false, loaded = false, extraTick = false, failed = false;
	const int frames;
	std::thread thread;
	Worker(int mode, QString ref, bool gpu, int adapter)
		: frames(blockSize(mode)), thread([this, mode, ref, gpu, adapter] {
			  try {
				  std::unique_ptr< Model > model;
				  unsigned generation = 0, server = 0;
				  for (;;) {
					  std::unique_lock< std::mutex > lock(mu);
					  wake.wait(lock, [&] { return stop || taken < serial || epoch != generation; });
					  if (stop)
						  return;
					  const bool changed = epoch != generation;
					  generation         = epoch;
					  const auto current = session;
					  const bool work    = taken < serial;
					  const auto job     = work ? ++taken : 0;
					  Block block;
					  if (work)
						  std::copy_n(pending[job % 2].begin(), frames, block.begin());
					  lock.unlock();
					  if (current != server || !current) {
						  model.reset();
						  server = current;
					  }
					  if (changed && model)
						  model->reset();
					  if (!current)
						  continue;
					  if (!model) {
						  if (!Isolation::check(mode, ref, gpu).isEmpty())
							  throw std::runtime_error("Missing model or voice sample");
						  initialize();
						  model = std::make_unique< Model >(mode, ref, gpu, adapter);
					  }
					  if (changed) {
						  lock.lock();
						  if (session == current)
							  loaded = true;
						  lock.unlock();
					  }
					  if (!work)
						  continue;
					  auto out = model->run(block);
					  lock.lock();
					  if (generation == epoch && serial - job <= 1 && !stop) {
						  std::copy_n(out.begin(), frames, output[job % 2].begin());
						  completed[job % 2] = job;
					  }
				  }
			  } catch (const std::exception &e) {
				  qWarning("Voice isolation: %s", e.what());
				  std::lock_guard< std::mutex > lock(mu);
				  failed = true;
				  QMetaObject::invokeMethod(
					  QCoreApplication::instance(),
					  [gpu] {
						  QMessageBox::warning(
							  nullptr, QStringLiteral("人声隔离"),
							  gpu ? QStringLiteral("GPU 隔离启动或运行失败，已暂停发送麦克风声音。请切换到 "
												   "CPU，或检查显卡驱动和 AI 组件。")
								  : QStringLiteral("AI "
												   "隔离无法运行，已暂停发送麦克风声音。请检查组件和样本，或在麦克风设"
												   "置中切回常规降噪。"));
					  },
					  Qt::QueuedConnection);
			  }
		  }) {}
	~Worker() {
		{
			std::lock_guard< std::mutex > lock(mu);
			stop = true;
		}
		wake.notify_one();
		thread.join();
	}
	Block playing{};
};
Isolation::Isolation(int mode, QString ref, bool gpu, int adapter)
	: worker(std::make_unique< Worker >(mode, ref, gpu, adapter)) {
}
Isolation::~Isolation() = default;
void Isolation::process(short *audio, bool muted, unsigned session) {
	auto &w           = *worker;
	const bool active = session && !muted;
	std::lock_guard< std::mutex > lock(w.mu);
	if (w.session != session || active != w.active) {
		if (w.session != session)
			w.loaded = false;
		w.session = session;
		w.active  = active;
		++w.epoch;
		w.serial = w.taken = 0;
		w.completed.fill(0);
		w.extraTick        = false;
		w.offset           = 0;
		w.playing.fill(0);
		w.wake.notify_one();
	}
	if (!session)
		return;
	if (!active || w.failed || !w.loaded) {
		std::fill_n(audio, 480, 0);
		return;
	}
	std::copy_n(audio, 480, w.input.begin() + w.offset);
	const bool boundary = w.offset + 480 == w.frames;
	auto play           = [&](std::uint64_t id) {
        if (id && w.completed[id % 2] == id)
            std::copy_n(w.output[id % 2].begin(), w.frames, w.playing.begin());
        else
            std::fill_n(w.playing.begin(), w.frames, 0);
	};
	// Fast path plays the first 10 ms as soon as the previous job is due.
	// On a missed deadline, slip by just one callback until mute or reconnect.
	// Never grow this delay further. Only an exact job identifier may play.
	if (w.extraTick) {
		if (w.offset == 0)
			play(w.serial - 1);
		std::copy_n(w.playing.begin() + w.offset, 480, audio);
	} else if (boundary && w.serial && w.completed[w.serial % 2] != w.serial) {
		w.extraTick = true;
		std::fill_n(audio, 480, 0);
	} else {
		if (boundary)
			play(w.serial);
		std::copy_n(w.playing.begin() + (boundary ? 0 : w.offset + 480), 480, audio);
	}
	if (boundary) {
		w.offset = 0;
		++w.serial;
		if (w.serial - w.taken > 2)
			w.taken = w.serial - 2;
		std::copy_n(w.input.begin(), w.frames, w.pending[w.serial % 2].begin());
		w.wake.notify_one();
	} else
		w.offset += 480;
}

// Isolated, user-initiated throughput probe. No microphone or network access.
QString Isolation::benchmark(int mode, const QString &reference, bool gpu, int adapter) {
	if (!mode)
		return QStringLiteral("常规模式未启用 AI。");
	auto error = check(mode, reference, gpu);
	if (!error.isEmpty())
		return error;
	try {
		initialize();
		std::unique_ptr< QTemporaryDir > trace;
		if (gpu)
			trace = std::make_unique< QTemporaryDir >();
		Model model(mode, reference, gpu, adapter, trace && trace->isValid() ? trace->path() : QString());
		QString diagnostics;
		using Clock = std::chrono::steady_clock;
		std::vector< double > elapsed;
		const int samples = blockSize(mode), limit = samples / 48;
		Block audio{};
		int late      = 0;
		unsigned seed = 1;
		for (int j = -5; j < 60; j++) {
			for (int i = 0; i < samples; i++) {
				seed     = 1664525u * seed + 1013904223u;
				audio[size_t(i)] = short(4200 * std::sin((i + j * samples) * 0.027) + int(seed >> 21) - 1024);
			}
			if (j == 0 && gpu)
				diagnostics = model.report();
			auto start = Clock::now();
			model.run(audio);
			double ms = std::chrono::duration< double, std::milli >(Clock::now() - start).count();
			if (j < 0)
				continue;
			elapsed.push_back(ms);
			late += ms > limit;
		}
		std::sort(elapsed.begin(), elapsed.end());
		// Per-model signal delays measured by correlation at 48 kHz, plus block collection and one inference interval.
		const int signalDelay[] = { 0, 2172, 3708, 1212, 960, 960 };
		return diagnostics
			   + QStringLiteral(
					 "AI 额外延迟约 %1 ms（超时可增加 10 ms）\n每块处理实测中位数 %2 ms，P95 %3 ms\n每块预算 %4 "
					 "ms，超时 %5 / 60%6")
					 .arg(2 * limit - 10 + signalDelay[mode] / 48., 0, 'f', 1)
					 .arg((elapsed[29] + elapsed[30]) / 2, 0, 'f', 2)
					 .arg(elapsed[56], 0, 'f', 2)
					 .arg(limit)
					 .arg(late)
					 .arg(late ? QStringLiteral("，可能断音，建议试用更轻的档位或切换设备。") : QString());
	} catch (const std::exception &) {
		return gpu ? QStringLiteral(
				   "未能确认 DirectML 计算，可能是模型没有分配到 GPU、设备不可用或测试失败。请检查驱动或切换到 CPU。")
				   : QStringLiteral("AI 测试失败，请检查组件与声纹样本。");
	}
}
