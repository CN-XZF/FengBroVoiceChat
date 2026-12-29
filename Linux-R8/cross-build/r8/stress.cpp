#include "ChannelOverlap.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <random>
#include <cassert>
struct Mock : ChannelOverlap::Backend {
	int resets=0, calls=0;
	bool exchange(const ChannelOverlap::Input &in,std::uint64_t &ticket,ChannelOverlap::Result &out) override{
		assert(in.valid>=80&&in.valid<=480&&in.channels>=2&&in.channels<=8);
		if(!ticket)++resets;
		++calls;
		bool completed=ticket!=0;
		ticket=unsigned(calls);out.fill(0);
		return completed;
	}
};
int main(){
	ChannelOverlap m;
	Mock mock;
	std::mt19937 rand(1942);
	std::array<std::array<float,2048>,8> wave{};
	for(auto &x:wave)for(auto &f:x)f=(int(rand()%1000)-500)*.0002f;
	ChannelOverlap::Source channels[8]{};
	for(int step=0;step<3000;step++){
		unsigned n=0;
		for(unsigned i=0;i<8;i++){
			if(step%60<35 ? i<4 : (rand()%2!=0))
				channels[n++]={1+i,wave[i].data(),bool(i%2)};
		}
		unsigned Hz[]={8000,16000,44100,48000,96000,192000};
		unsigned frames=1+rand()%1024;
		m.process(channels,n,frames,Hz[step/500],&mock);
		for(unsigned j=1;j<=8;j++){float f=m.gain(j);assert(f>=0.f&&f<=1.f);}
	}
	assert(mock.resets>2);
	printf("PASS 3000 variable callbacks, 6 rates, mock backend %d calls, %d fresh streams\n",mock.calls,mock.resets);
}
