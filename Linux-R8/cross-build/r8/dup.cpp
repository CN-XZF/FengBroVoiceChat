#include "ChannelOverlap.h"
#include <cstdio>
#include <ctime>
#include <cassert>
#include <vector>
#include <opus/opus.h>
using V=std::vector<float>;
constexpr int N=48000*12;
V load(char *path){
 FILE *fp=fopen(path,"rb");assert(fp);V v(N);assert(fread(v.data(),4,N,fp)==N);fclose(fp);
 double power=0;for(auto x:v)power+=x*x;for(auto &x:v)x*=float(.08/sqrt(power/N));return v;
}
V codec(const V&x){
 int err;auto enc=opus_encoder_create(48000,1,OPUS_APPLICATION_VOIP,&err);auto dec=opus_decoder_create(48000,1,&err);V y(N);
 opus_encoder_ctl(enc,OPUS_SET_BITRATE(64000));
 for(int i=0;i<N;i+=960){unsigned char packet[1500];int n=opus_encode_float(enc,x.data()+i,960,packet,1500);assert(opus_decode_float(dec,packet,n,y.data()+i,960,0)==960);}
 opus_encoder_destroy(enc);opus_decoder_destroy(dec);return y;
}
int main(int argc,char **argv){
 assert(argc==3);auto a=load(argv[1]),b=load(argv[2]);auto x=codec(a);
 for(int lag:{0,17,42,78,120,180,199,220,-1,-2,-3}){
 V v(N);for(int i=0;i<N;i++){
 int j=i-48*std::max(0,lag)-7;
 if(j>670)v[i]=.31f*(a[j]+.29f*a[j-658]);
 if(lag==-1)v[i]=.34f*b[i];
 if(lag==-2)v[i]+=.45f*b[i];
 if(lag==-3)v[i]=a[i];
 }
 auto y=codec(v);ChannelOverlap state;double before=0,after=0;int hits=0;auto start=clock();
 for(int i=0;i<N;i+=480){
 ChannelOverlap::Source s[]={{1,x.data()+i,false},{2,y.data()+i,false}};
 state.process(s,2,480,48000);auto g=state.gain(2);if(g<1)hits++;
 for(int k=0;k<480;k++){double power=y[i+k]*y[i+k];before+=power;double f=state.previous(2)+(g-state.previous(2))*(k+1)/480.;after+=power*f*f;}
 }
 printf("lag %d hits %d attenuation %.2f dB CPU %.2f ms/s\n",lag,hits,-10*log10(after/before),1000.*(clock()-start)/CLOCKS_PER_SEC/12);
 state.process(nullptr,0,0,0);assert(state.gain(2)==1);
 }
}
