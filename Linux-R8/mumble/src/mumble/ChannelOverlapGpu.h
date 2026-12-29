#pragma once
#include "ChannelOverlap.h"
#ifdef _WIN32
#	include <QCoreApplication>
#	include <QMessageBox>
#	include <atomic>
#	include <condition_variable>
#	include <cstring>
#	include <d3d11.h>
#	include <d3dcompiler.h>
#	include <mutex>
#	include <thread>
#	include <wrl/client.h>

// Private device: no graphics commands run on the audio callback.
// Up to 8 groups select the strongest normalized correlation for each track.
// The low twelve bits encode reference and delay; high bits rank accepted scores.
class ChannelOverlapGpu final : public ChannelOverlap::Backend {
	template< typename T > using Ptr = Microsoft::WRL::ComPtr< T >;
	using Input                      = ChannelOverlap::Input;
	using Result                     = ChannelOverlap::Result;
	static_assert(sizeof(Input) == 15376 && sizeof(Result) == 32);
	struct Module {
		HMODULE handle;
		explicit Module(const wchar_t *name) : handle(LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {}
		~Module() {
			if (handle)
				FreeLibrary(handle);
		}
	};
	struct Compute {
		Module dll{ L"d3d11.dll" };
		Ptr< ID3D11Device > dev;
		Ptr< ID3D11DeviceContext > ctx;
		Ptr< ID3D11ComputeShader > shader;
		Ptr< ID3D11Buffer > input, output, staging;
		Ptr< ID3D11UnorderedAccessView > view;
		bool init() {
			Module compiler(L"d3dcompiler_47.dll");
			if (!dll.handle || !compiler.handle)
				return false;
			auto create =
				reinterpret_cast< decltype(&D3D11CreateDevice) >(GetProcAddress(dll.handle, "D3D11CreateDevice"));
			auto compile = reinterpret_cast< decltype(&D3DCompile) >(GetProcAddress(compiler.handle, "D3DCompile"));
			if (!create || !compile)
				return false;
			const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
			if (FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
							  dev.GetAddressOf(), nullptr, ctx.GetAddressOf())))
				return false;
			static constexpr char source[] = R"shader(
cbuffer Signals : register(b0) { float4 pcm[960]; uint channels; uint validCount; uint2 padding; };
RWStructuredBuffer<uint> winners : register(u0);
groupshared uint bestKey;
[numthreads(416,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
 if(lane==0)bestKey=0;
 GroupMemoryBarrierWithGroupSync();
 uint a=group.x;
 uint key=0;
 if(lane<=400 && lane+80<=validCount){
  [loop] for(uint b=0;b<channels;b++){
   if(a==b)continue;
   float xx=0,yy=0,xy=0,sx=0,sy=0,sd=0;
   [loop] for(uint k=0;k<80;k++){
    float x=pcm[(400+k)*2+(a>>2)][a&3],y=pcm[(400+k-lane)*2+(b>>2)][b&3];
    xx+=x*x;yy+=y*y;xy+=x*y;
    if(k>=60){sx+=x*x;sy+=y*y;sd+=x*y;}
   }
   if(xx>0.000008 && yy>=3.16*xx && xy*xy>0.60*xx*yy && sx*2<=sy && sd*sd>=0.45*sx*sy){
    uint score=(uint)(saturate(xy*xy/(xx*yy))*1048575.0);
    key=max(key,(score<<12)|(b<<9)|lane);
   }
  }
 }
 InterlockedMax(bestKey,key);
 GroupMemoryBarrierWithGroupSync();
 if(lane==0) winners[a]=bestKey;
}
)shader";
			Ptr< ID3DBlob > code, errors;
			if (FAILED(compile(source, sizeof(source) - 1, nullptr, nullptr, nullptr, "main", "cs_5_0",
							   D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
				if (errors)
					qWarning("Overlap shader: %s", static_cast< const char * >(errors->GetBufferPointer()));
				return false;
			}
			if (FAILED(dev->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
												shader.GetAddressOf())))
				return false;
			D3D11_BUFFER_DESC d{};
			d.ByteWidth = sizeof(Input);
			d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			if (FAILED(dev->CreateBuffer(&d, nullptr, input.GetAddressOf())))
				return false;
			d.ByteWidth           = sizeof(Result);
			d.BindFlags           = D3D11_BIND_UNORDERED_ACCESS;
			d.MiscFlags           = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
			d.StructureByteStride = 4;
			if (FAILED(dev->CreateBuffer(&d, nullptr, output.GetAddressOf())))
				return false;
			D3D11_UNORDERED_ACCESS_VIEW_DESC u{};
			u.ViewDimension      = D3D11_UAV_DIMENSION_BUFFER;
			u.Buffer.NumElements = 8;
			if (FAILED(dev->CreateUnorderedAccessView(output.Get(), &u, view.GetAddressOf())))
				return false;
			d                = {};
			d.ByteWidth      = sizeof(Result);
			d.Usage          = D3D11_USAGE_STAGING;
			d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (FAILED(dev->CreateBuffer(&d, nullptr, staging.GetAddressOf())))
				return false;
			ctx->CSSetShader(shader.Get(), nullptr, 0);
			ctx->CSSetConstantBuffers(0, 1, input.GetAddressOf());
			ctx->CSSetUnorderedAccessViews(0, 1, view.GetAddressOf(), nullptr);
			return true;
		}
		bool run(const Input &data, Result &answer) {
			ctx->UpdateSubresource(input.Get(), 0, nullptr, &data, 0, 0);
			ctx->Dispatch(data.channels, 1, 1);
			ctx->CopyResource(staging.Get(), output.Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return false;
			std::memcpy(answer.data(), mapped.pData, sizeof(Result));
			ctx->Unmap(staging.Get(), 0);
			return true;
		}
	};
	std::mutex mu;
	std::condition_variable signal;
	Input pending{};
	Result result{};
	std::uint64_t submitted = 0, completed = 0;
	bool stop = false, ready = false;
	std::thread worker;
	void run() {
		Compute compute;
		if (compute.init()) {
			std::unique_lock< std::mutex > lock(mu);
			ready = true;
			for (;;) {
				signal.wait(lock, [this] { return stop || submitted != completed; });
				if (stop)
					return;
				auto data = pending;
				auto job  = submitted;
				lock.unlock();
				Result out{};
				bool ok = compute.run(data, out);
				lock.lock();
				if (!ok) {
					ready = false;
					break;
				}
				result    = out;
				completed = job;
			}
		}
		QMetaObject::invokeMethod(
			QCoreApplication::instance(),
			[] {
				QMessageBox::information(nullptr, QStringLiteral("同频道去重"),
										 QStringLiteral("DirectX 11 计算不可用，本次播放已改用 CPU。"));
			},
			Qt::QueuedConnection);
	}

public:
	ChannelOverlapGpu() : worker([this] { run(); }) {}
	~ChannelOverlapGpu() override {
		{
			std::lock_guard< std::mutex > lock(mu);
			stop = true;
		}
		signal.notify_one();
		worker.join();
	}
	bool exchange(const Input &data, std::uint64_t &ticket, Result &out) override {
		std::unique_lock< std::mutex > lock(mu, std::try_to_lock);
		if (!lock || !ready || submitted != completed) {
			ticket = 0;
			return false;
		}
		if (ticket && ticket == completed)
			out = result;
		pending = data;
		ticket  = ++submitted;
		signal.notify_one();
		return true;
	}
};
#endif
