#include "ChannelOverlap.h"
#include <random>
#include <cstdio>
#include <cassert>
#include <vector>
#include <cmath>
int main(){
	for(unsigned hz:{44100u,48000u}){
		const unsigned frames=hz*6,lag=hz/5;
		std::vector<float> a(frames),b(frames),extra(frames),stereo(2*frames);
		std::mt19937 rng(801);
		std::normal_distribution<float> noise(0,.08f);
		for(unsigned i=0;i<frames;i++){
			a[i]=noise(rng);extra[i]=noise(rng);
			b[i]=i>=lag?.31f*a[i-lag]:0;
			stereo[2*i]=stereo[2*i+1]=b[i];
		}
		ChannelOverlap m;
		unsigned hits=0,total=0,errors=0;
		double in=0,out=0;
		for(unsigned i=0;i<frames;){
			const unsigned len=std::min(497u,frames-i);
			ChannelOverlap::Source s[]={{1,extra.data()+i,false},{2,a.data()+i,false},{3,stereo.data()+2*i,true}};
			const bool third=(i/(hz/8))%2;
			m.process(s+!third,third?3:2,len,hz);
			errors+=m.gain(1)<.999f||m.gain(2)<.999f;
			if(i>hz/2){
				++total;
				hits+=m.gain(3)<.1f;
				for(unsigned k=0;k<len;k++){
					double g=m.previous(3)+(m.gain(3)-m.previous(3))*(k+1)/len;
					double e=b[i+k]*b[i+k];in+=e;out+=e*g*g;
				}
			}
			i+=len;
		}
		printf("%u Hz, matches %u/%u, wrong attenuation %u, residual %.5f%%, %.2f dB\n",hz,hits,total,errors,100*out/in,10*std::log10(in/out));
		assert(!errors);
#ifndef BASELINE
		assert(hits>=total*.98);
#endif
		ChannelOverlap::Source other[]={{3,b.data(),false},{4,extra.data(),false}};
		m.process(other,2,100,hz);
		assert(m.gain(3)==1.f&&m.gain(4)==1.f);
		m.process(nullptr,0,0,hz);
		assert(m.gain(3)==1.f);
	}
}
