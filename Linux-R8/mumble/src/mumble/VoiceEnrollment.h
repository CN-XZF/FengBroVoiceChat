#pragma once
#include "RoomGate.h"
#include <QByteArray>
#include <QDataStream>
#include <QIODevice>
#include <algorithm>
#include <atomic>
#include <mutex>

// One modal recorder. No allocation or mutex on the inactive audio path.
namespace VoiceEnrollment {
constexpr int frames = 300, samples = 480, bytes = 2 * samples;
inline std::atomic_bool privateMode{ false };
inline std::mutex guard;
inline QByteArray pcm;
inline int filled = 0;
inline RoomGate::Levels levels{};
inline bool measuring = false;
inline void beginLevels() {
	std::lock_guard< std::mutex > lock(guard);
	measuring = true;
	levels.fill(0.f);
	filled = 0;
}
inline RoomGate::Levels takeLevels() {
	std::lock_guard< std::mutex > lock(guard);
	RoomGate::Levels result{};
	if (measuring && filled == RoomGate::frames)
		result = levels;
	measuring = false;
	levels.fill(0.f);
	filled = 0;
	return result;
}
inline void begin() {
	std::lock_guard< std::mutex > lock(guard);
	measuring = false;
	pcm.fill(0, frames * bytes);
	filled = 0;
}
inline void reset() {
	std::lock_guard< std::mutex > lock(guard);
	measuring = false;
	levels.fill(0.f);
	pcm.fill(0);
	pcm    = {};
	filled = 0;
}
inline bool capture(short *source) {
	if (!privateMode.load(std::memory_order_acquire))
		return false;
	{
		std::lock_guard< std::mutex > lock(guard);
		if (measuring) {
			if (filled < RoomGate::frames)
				levels[static_cast<std::size_t>(filled++)] = RoomGate::inputDb(source);
		} else if (!pcm.isEmpty() && filled < frames) {
			auto dest = pcm.data() + filled * bytes;
			for (int i = 0; i < samples; i++) {
				unsigned value  = static_cast< unsigned short >(source[i]);
				dest[2 * i]     = char(value & 255);
				dest[2 * i + 1] = char(value >> 8);
			}
			++filled;
		}
	}
	std::fill_n(source, samples, 0);
	return true;
}
inline int progress() {
	std::lock_guard< std::mutex > lock(guard);
	return filled;
}
inline QByteArray wav() {
	std::lock_guard< std::mutex > lock(guard);
	if (measuring || filled != frames || pcm.size() != frames * bytes)
		return {};
	QByteArray out;
	QDataStream stream(&out, QIODevice::WriteOnly);
	stream.setByteOrder(QDataStream::LittleEndian);
	out.reserve(44 + pcm.size());
	stream.writeRawData("RIFF", 4);
	stream << quint32(36 + pcm.size());
	stream.writeRawData("WAVEfmt ", 8);
	stream << quint32(16) << quint16(1) << quint16(1) << quint32(48000) << quint32(96000) << quint16(2) << quint16(16);
	stream.writeRawData("data", 4);
	stream << quint32(pcm.size());
	out.append(pcm);
	return out;
}
} // namespace VoiceEnrollment
