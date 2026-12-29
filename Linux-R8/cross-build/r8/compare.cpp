#include "AudioPreprocessor.h"
#include "AdaptiveGate.h"
#include "RoomGate.h"
#include <cassert>
#include <cstdio>
#include <vector>
using Wave=std::vector<float>;
using namespace RoomGate;
struct Sample {
	Wave audio;
	explicit Sample(const char* name):audio(1300*480) {
		auto f=fopen(name,"rb");assert(f);assert(fread(audio.data(),4,audio.size(),f)==audio.size());fclose(f);
		std::array<float,1000> level{};
		for(int i=0;i<1000;i++){
			double e=1e-14;
			for(int j=0;j<480;j++){auto x=audio[i*480+j];e+=x*x;}
			level[i]=std::sqrt(e/480);
		}
		std::sort(level.begin(),level.end());
		for(float &v:audio)v*=32768.f/level[949];
	}
	void fill(short *data,int frame,float peak)const{
		float k=std::pow(10.f,peak/20.f);
		for(int i=0;i<480;i++)data[i]=short(std::clamp(k*audio[frame*480+i],-32767.f,32767.f));
	}
	Levels calibration(float peak)const{
		Levels levels;
		for(int i=0;i<frames;i++){short data[480];fill(data,1000+i,peak);levels[i]=inputDb(data);}
		return levels;
	}
};
struct Condition {
	AudioPreprocessor ap;
	NearFieldSpeech::AdaptiveGate baseline;
	Gate calibrated;
	int count[2]{};
	double energy[2]{}, total=0;
	Condition(){
		assert(ap.init(48000,480));ap.setVAD(true);ap.setAGC(true);ap.setDereverb(true);
		ap.setAGCTarget(30000);ap.setAGCMaxGain(18);ap.setAGCDecrement(-60);ap.setNoiseSuppress(-60);
	}
	void frame(const Sample&w,int i,float peak,Profile profile,bool measure){
		short s[480];w.fill(s,i,peak);
		int gain=ap.getAGCGain();
		ap.setNoiseSuppress(-60-gain);ap.run(*s);
		double e=1;for(auto v:s)e+=v*v;
		float db=float(10*std::log10(e/480/32768/32768))-gain;
		bool vad=1.f+db/96.f>0.595f;
		bool pass[]{baseline.process(db,vad,40),profile.valid()?calibrated.process(profile,db,vad,40):false};
		if(!profile.valid())pass[1]=pass[0];
		if(measure){total+=e;for(int j=0;j<2;j++)if(pass[j]){++count[j];energy[j]+=e;}}
	}
};
int main(int argc,char**argv){
	assert(argc==3);
	puts("speaker,peak,gap,near95,far99,valid,open,v2_on,v3_on,v2_energy,v3_energy,v2_far_energy,v3_far_energy");
	for(int j=1;j<=2;j++){
		Sample near(argv[j]),far(argv[3-j]);
		for(float v:{-18.f,-22.f,-26.f,-30.f})for(float gap:{8.f,12.f,16.f}){
			auto profile=calibrate(near.calibration(v),far.calibration(v-gap));
			Condition solo,exchange;
			for(int i=0;i<1000;i++)solo.frame(near,i,v,profile,true);
			for(int i=0;i<1000;i+=100){
				for(int k=i;k<i+100;k++)exchange.frame(near,k,v,profile,false);
				for(int k=i;k<i+100;k++)exchange.frame(far,k,v-gap,profile,true);
			}
			printf("%d,%.0f,%.0f,%d,%d,%d,%.0f,%d,%d,%.5f,%.5f,%.5f,%.5f\n",j,v,gap,profile.local,profile.room,
				profile.valid(),profile.open(),exchange.count[0],exchange.count[1],
				solo.energy[0]/solo.total,solo.energy[1]/solo.total,exchange.energy[0]/exchange.total,exchange.energy[1]/exchange.total);
		}
	}
}
