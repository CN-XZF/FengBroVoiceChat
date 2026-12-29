#pragma once
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <vector>
#ifdef _WIN32
#	include <dxgi1_2.h>
#	include <wrl/client.h>
#endif
namespace VoiceCompute {
struct Adapter {
	int index;
	QString name;
	quint64 memory;
};
inline std::vector< Adapter > devices() {
	std::vector< Adapter > out;
#ifdef _WIN32
	auto lib = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!lib)
		return out;
	{
		auto create = reinterpret_cast< decltype(&CreateDXGIFactory1) >(GetProcAddress(lib, "CreateDXGIFactory1"));
		Microsoft::WRL::ComPtr< IDXGIFactory1 > factory;
		if (create && SUCCEEDED(create(IID_PPV_ARGS(factory.GetAddressOf())))) {
			for (UINT i = 0; i < 64; i++) {
				Microsoft::WRL::ComPtr< IDXGIAdapter1 > card;
				if (FAILED(factory->EnumAdapters1(i, card.GetAddressOf())))
					break;
				DXGI_ADAPTER_DESC1 desc{};
				if (FAILED(card->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
					continue;
				out.push_back(
					{ int(i), QString::fromWCharArray(desc.Description), quint64(desc.DedicatedVideoMemory) });
			}
		}
	}
	FreeLibrary(lib);
#endif
	return out;
}
inline Adapter select(const std::vector< Adapter > &cards, int preferred) {
	Adapter result{ -1, {}, 0 };
	for (const auto &card : cards) {
		if (preferred >= 0) {
			if (card.index == preferred)
				return card;
		} else if (result.index < 0 || card.memory > result.memory)
			result = card;
	}
	return result;
}
// Runtime events, not allocations or provider registration. Copies are excluded.
struct Trace {
	int gpu = 0, cpu = 0;
	void read(const QByteArray &json) {
		for (const auto &entry : QJsonDocument::fromJson(json).array()) {
			auto event = entry.toObject();
			if (event.value(QStringLiteral("cat")).toString() != QStringLiteral("Node")
				|| !event.value(QStringLiteral("name")).toString().endsWith(QStringLiteral("_kernel_time")))
				continue;
			auto args = event.value(QStringLiteral("args")).toObject();
			auto op   = args.value(QStringLiteral("op_name")).toString();
			if (op.startsWith(QStringLiteral("Memcpy")) || op == QStringLiteral("Shape"))
				continue;
			auto ep = args.value(QStringLiteral("provider")).toString();
			if (ep == QStringLiteral("DmlExecutionProvider"))
				gpu++;
			else if (ep == QStringLiteral("CPUExecutionProvider"))
				cpu++;
		}
	}
};
} // namespace VoiceCompute
