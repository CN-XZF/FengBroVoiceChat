#pragma once
#include "isolation/Isolation.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <opus.h>

// Match AudioInput's Opus configuration before server bandwidth overrides.
inline QString testVoiceLatency(int mode, const QString &reference, bool gpu, int packetMs, int bitrate, bool lowDelay,
								int adapter = -1) {
	const int app = lowDelay && bitrate >= 64000 ? OPUS_APPLICATION_RESTRICTED_LOWDELAY
												 : bitrate >= 32000 ? OPUS_APPLICATION_AUDIO : OPUS_APPLICATION_VOIP;
	std::unique_ptr< OpusEncoder, decltype(&opus_encoder_destroy) > enc(opus_encoder_create(48000, 1, app, nullptr),
																		opus_encoder_destroy);
	std::unique_ptr< OpusDecoder, decltype(&opus_decoder_destroy) > dec(opus_decoder_create(48000, 1, nullptr),
																		opus_decoder_destroy);
	const auto failure = QStringLiteral("Opus 测试失败，请检查分包时长和码率。");
	int look           = 0;
	if (!enc || !dec || packetMs <= 0 || packetMs > 60
		|| opus_encoder_ctl(enc.get(), OPUS_SET_BITRATE(bitrate)) != OPUS_OK
		|| opus_encoder_ctl(enc.get(), OPUS_SET_VBR(0)) != OPUS_OK
		|| opus_encoder_ctl(enc.get(), OPUS_GET_LOOKAHEAD(&look)) != OPUS_OK)
		return failure;
	using Clock = std::chrono::steady_clock;
	std::array< double, 60 > elapsed{};
	std::array< opus_int16, 2880 > input{}, out{};
	std::array< unsigned char, 4096 > data{};
	int n = packetMs * 48;
	for (int j = -5; j < 60; j++) {
		for (int i = 0; i < n; i++)
			input[size_t(i)] = opus_int16(5000 * std::sin(0.037 * (j * n + i)));
		auto start = Clock::now();
		auto len   = opus_encode(enc.get(), input.data(), n, data.data(), int(data.size()));
		if (len <= 0 || opus_decode(dec.get(), data.data(), len, out.data(), n, 0) != n)
			return failure;
		if (j >= 0)
			elapsed[size_t(j)] = std::chrono::duration< double, std::milli >(Clock::now() - start).count();
	}
	std::sort(elapsed.begin(), elapsed.end());
	return QStringLiteral("每包 %1 ms，Opus 前瞻 %2 ms\n本地编解码实测中位数 %3 ms，P95 %4 ms\n\n")
			   .arg(packetMs)
			   .arg(look / 48., 0, 'f', 1)
			   .arg((elapsed[29] + elapsed[30]) / 2, 0, 'f', 2)
			   .arg(elapsed[56], 0, 'f', 2)
		   + Isolation::benchmark(mode, reference, gpu, adapter);
}
