// CPU and DirectML streaming for Nearfield, VoxLock and PureVox V4.
// Model contracts and attribution: see isolation/README.md and runtime notices.
#define ORT_API_MANUAL_INIT
#include "Isolation.h"
#include "PureVox.h"
#include "ort/onnxruntime_cxx_api.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QMessageBox>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <cstdint>
#include <deque>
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
	Ort::Env env{ ORT_LOGGING_LEVEL_ERROR, "FengBro" };
	Ort::SessionOptions opts;
	Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
	Ort::Session session{ nullptr };
	std::vector< Ort::Value > voice;
	int look;
	std::unique_ptr< PureVox > pure;
	// 20 ms at 16 kHz spans 2.5 hops. Carry 64 samples every other call.
	int carry = 0;
	std::array< float, 64 > remainder{};
	Samples h, c;
	std::array< float, 512 > win{}, ola{};
	std::array< float, 1024 > audio{};
	std::deque< std::array< float, 514 > > history;
	std::array< Complex, 256 > roots{};
	std::array< float, 63 > fir{}, down{}, up{};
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
	Model(int mode, const QString &ref, bool gpu = false)
		: look(mode == 1 ? 2 : mode == 2 ? 6 : 0), h(look ? 32768 : 49152), c(49152) {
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
			Ort::ThrowOnError(append(opts, 0));
#else
			throw std::runtime_error("DirectML requires Windows");
#endif
		}
		opts.SetIntraOpNumThreads(1);
		opts.SetInterOpNumThreads(1);
		opts.AddConfigEntry("session.intra_op.allow_spinning", "0");
		opts.AddConfigEntry("session.inter_op.allow_spinning", "0");
		if (mode >= 4) {
			session = load(models[mode]);
			if (mode == 5) {
				auto sample = readVoice(ref, 48000);
				if (sample.size() != 144000)
					throw std::runtime_error("Invalid voice reference");
				// Enrollment runs once on CPU. Only the streaming model uses the selected accelerator.
				Ort::SessionOptions cpu;
				cpu.SetIntraOpNumThreads(1);
				cpu.SetInterOpNumThreads(1);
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
				pure = std::make_unique< PureVox >(session, mem, y[0].GetTensorData< float >());
			} else
				pure = std::make_unique< PureVox >(session, mem, nullptr);
			return;
		}
		if (!look) {
			auto sample = readVoice(ref);
			if (sample.empty())
				throw std::runtime_error("Invalid reference WAV");
			auto enroll      = load("enroll.onnx");
			auto in          = tensor(sample.data(), sample.size(), { 1, 48000 });
			const char *name = "enroll", *outputs[] = { "enroll_n", "k", "v" };
			voice = enroll.Run(Ort::RunOptions{ nullptr }, &name, &in, 1, outputs, 3);
		}
		session = load(models[mode]);
		for (int i = 0; i < 512; i++)
			win[i] = .5f - .5f * std::cos(2 * pi * i / 512);
		for (int i = 0; i < 256; i++)
			roots[i] = std::polar(1.f, -2 * pi * i / 512);
		for (int i = -31; i <= 31; i++)
			fir[i + 31] = (i ? std::sin(.30f * pi * i) / (pi * i) : .30f) * (.54f + .46f * std::cos(pi * i / 31));
	}
	void reset() {
		if (pure)
			pure->reset();
		carry = 0;
		remainder.fill(0);
		std::fill(h.begin(), h.end(), 0);
		std::fill(c.begin(), c.end(), 0);
		history.clear();
		ola.fill(0);
		audio.fill(0);
		down.fill(0);
		up.fill(0);
	}
	void fft(std::array< Complex, 512 > &a, bool inverse) {
		for (int i = 1, j = 0; i < 512; ++i) {
			int bit = 256;
			while (j & bit) {
				j ^= bit;
				bit >>= 1;
			}
			j ^= bit;
			if (i < j)
				std::swap(a[i], a[j]);
		}
		for (int m = 1; m < 512; m *= 2)
			for (int i = 0; i < 512; i += 2 * m)
				for (int k = 0; k < m; k++) {
					auto w       = roots[k * 256 / m];
					auto t       = a[i + k + m] * (inverse ? std::conj(w) : w);
					a[i + k + m] = a[i + k] - t;
					a[i + k] += t;
				}
	}
	// Variable hop count keeps the 384-sample STFT overlap across calls.
	void infer(float *out, int hops) {
		std::array< float, 2570 > x{}, xd{};
		std::vector< Ort::Value > y;
		if (look) {
			for (int j = 0; j < hops; j++) {
				std::array< Complex, 512 > a;
				for (int i = 0; i < 512; i++)
					a[i] = audio[j * 128 + i] * win[i];
				fft(a, false);
				history.emplace_back();
				auto &s = history.back();
				for (int i = 0; i < 257; i++) {
					s[2 * i]     = a[i].real();
					s[2 * i + 1] = a[i].imag();
				}
				std::copy(s.begin(), s.end(), x.begin() + 514 * j);
				if (int(history.size()) > look) {
					std::copy(history.front().begin(), history.front().end(), xd.begin() + 514 * j);
					history.pop_front();
				}
			}
			const char *in[] = { "x", "xd", "state" }, *names[] = { "y", "new_state" };
			Ort::Value v[] = { tensor(x.data(), size_t(hops) * 514, { hops, 257, 2 }),
							   tensor(xd.data(), size_t(hops) * 514, { hops, 257, 2 }),
							   tensor(h.data(), h.size(), { 4, 64, 128 }) };
			y              = session.Run(Ort::RunOptions{ nullptr }, in, v, 3, names, 2);
		} else {
			const char *in[] = { "wav", "enroll_n", "k", "v", "h", "c" }, *names[] = { "frames", "h_out", "c_out" };
			Ort::Value v[] = { tensor(audio.data(), 1024, { 1, 1024 }),
							   std::move(voice[0]),
							   std::move(voice[1]),
							   std::move(voice[2]),
							   tensor(h.data(), h.size(), { 6, 32, 256 }),
							   tensor(c.data(), c.size(), { 6, 32, 256 }) };
			y              = session.Run(Ort::RunOptions{ nullptr }, in, v, 6, names, 3);
			for (int i = 0; i < 3; i++)
				voice[i] = std::move(v[i + 1]);
		}
		auto data = [&](int index, size_t n) {
			if (y[index].GetTensorTypeAndShapeInfo().GetElementCount() != n)
				throw std::runtime_error("Unexpected model dimensions");
			return y[index].GetTensorData< float >();
		};
		std::copy_n(data(1, h.size()), h.size(), h.begin());
		if (!look)
			std::copy_n(data(2, c.size()), c.size(), c.begin());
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
		const int frames = look ? 960 : 1920;
		auto filter      = [&](auto &buf, float value) {
            std::move(buf.begin() + 1, buf.end(), buf.begin());
			buf.back() = value;
			float sum  = 0;
			for (int i = 0; i < 63; i++)
				sum += buf[i] * fir[i];
			return sum;
		};
		for (int i = 0; i < frames; i++) {
			float v = filter(down, b[i] / 32768.f);
			if (i % 3 == 2)
				audio[384 + carry + i / 3] = v;
		}
		float signal[640]{};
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
		for (int i = 0; i < frames; i++) {
			float v = filter(up, i % 3 ? 0.f : 3.f * signal[i / 3]);
			if (!std::isfinite(v))
				throw std::runtime_error("Invalid model output");
			result[i] = static_cast< short >(std::clamp(v * 32768.f, -32768.f, 32767.f));
		}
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
	Block input{}, output{}, pending{};
	int offset       = 0;
	unsigned session = 0, epoch = 0;
	std::uint64_t serial = 0;
	bool stop = false, active = false, queued = false, ready = false, failed = false;
	const int frames;
	std::thread thread;
	Worker(int mode, QString ref, bool gpu)
		: frames(blockSize(mode)), thread([this, mode, ref, gpu] {
			  try {
				  std::unique_ptr< Model > model;
				  unsigned generation = 0, server = 0;
				  for (;;) {
					  std::unique_lock< std::mutex > lock(mu);
					  wake.wait(lock, [&] { return stop || queued || epoch != generation; });
					  if (stop)
						  return;
					  const bool changed = epoch != generation;
					  generation         = epoch;
					  const auto current = session;
					  const auto job     = serial;
					  const bool work    = queued;
					  auto block         = pending;
					  queued             = false;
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
						  model = std::make_unique< Model >(mode, ref, gpu);
						  // Discard audio captured while loading to avoid a stale burst.
						  continue;
					  }
					  if (!work)
						  continue;
					  auto out = model->run(block);
					  lock.lock();
					  if (generation == epoch && job == serial && !stop) {
						  output = out;
						  ready  = true;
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
Isolation::Isolation(int mode, QString ref, bool gpu) : worker(std::make_unique< Worker >(mode, ref, gpu)) {
}
Isolation::~Isolation() = default;
void Isolation::process(short *audio, bool muted, unsigned session) {
	auto &w           = *worker;
	const bool active = session && !muted;
	std::lock_guard< std::mutex > lock(w.mu);
	if (w.session != session || active != w.active) {
		w.session = session;
		w.active  = active;
		++w.epoch;
		w.queued = w.ready = false;
		w.offset           = 0;
		w.playing.fill(0);
		w.wake.notify_one();
	}
	if (!session)
		return;
	if (!active || w.failed) {
		std::fill_n(audio, 480, 0);
		return;
	}
	std::copy_n(audio, 480, w.input.begin() + w.offset);
	std::copy_n(w.playing.begin() + w.offset, 480, audio);
	w.offset += 480;
	if (w.offset == w.frames) {
		// Commit at the next block boundary. A late result is discarded,
		// never played on a later talk spurt.
		if (w.ready)
			w.playing = w.output;
		else
			w.playing.fill(0);
		w.ready = false;
		++w.serial;
		w.offset  = 0;
		w.pending = w.input;
		w.queued  = true;
		w.wake.notify_one();
	}
}

// Isolated, user-initiated throughput probe. No microphone or network access.
QString Isolation::benchmark(int mode, const QString &reference, bool gpu) {
	if (!mode)
		return QStringLiteral("常规模式未启用 AI。");
	auto error = check(mode, reference, gpu);
	if (!error.isEmpty())
		return error;
	try {
		initialize();
		Model model(mode, reference, gpu);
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
			auto start = Clock::now();
			model.run(audio);
			double ms = std::chrono::duration< double, std::milli >(Clock::now() - start).count();
			if (j < 0)
				continue;
			elapsed.push_back(ms);
			late += ms > limit;
		}
		std::sort(elapsed.begin(), elapsed.end());
		// Per-model signal delays measured by correlation at 48 kHz, plus two worker blocks.
		const int signalDelay[] = { 0, 2172, 3708, 1212, 960, 960 };
		return QStringLiteral("AI 额外延迟约 %1 ms（模型与缓冲估算）\n每块处理实测中位数 %2 ms，P95 %3 ms\n每块预算 %4 "
							  "ms，超时 %5 / 60%6")
			.arg(2 * limit + signalDelay[mode] / 48., 0, 'f', 1)
			.arg((elapsed[29] + elapsed[30]) / 2, 0, 'f', 2)
			.arg(elapsed[56], 0, 'f', 2)
			.arg(limit)
			.arg(late)
			.arg(late ? QStringLiteral("，可能断音，建议试用更轻的档位或切换设备。") : QString());
	} catch (const std::exception &) {
		return QStringLiteral("AI 测试失败，请检查组件、声纹样本和驱动，或切换到 CPU。");
	}
}
