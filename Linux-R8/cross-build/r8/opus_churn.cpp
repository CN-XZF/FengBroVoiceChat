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
int main(int argc,char**argv){
 assert(argc==3);
 puts("speaker,delay_ms,churn_ms,residual_percent,attenuation_db,false_attenuations");
 for(int j=1;j<=2;j++){
 auto a=load(argv[j]),b=load(argv[3-j]);auto x=codec(a),z=codec(b);
 for(int lag:{0,17,42,78,120,180,199,-1}){
 V v(N);for(int i=0;i<N;i++){
 int k=i-48*std::max(0,lag)-7;
 if(k>670)v[i]=.31f*(a[k]+.29f*a[k-658]);
 if(lag==-1)v[i]=.34f*b[i];
 }
 auto y=codec(v);
 for(int churn:{0,125,350,800}){
 ChannelOverlap state;double before=0,after=0;int wrong=0;
 for(int i=0;i<N;i+=480){
 ChannelOverlap::Source s[]={{1,z.data()+i,false},{2,x.data()+i,false},{3,y.data()+i,false}};
 bool join=lag>=0&&churn&&(i/(churn*48))%2;
 state.process(s+!join,join?3:2,480,48000);auto g=state.gain(3);
 wrong+=state.gain(1)<.999f||state.gain(2)<.999f||(lag==-1&&g<.999f);
 for(int k=0;k<480;k++){double power=y[i+k]*y[i+k];before+=power;double f=state.previous(3)+(g-state.previous(3))*(k+1)/480.;after+=power*f*f;}
 }
 printf("%d,%d,%d,%.5f,%.3f,%d\n",j,lag,churn,after/before*100,-10*log10(after/before),wrong);
 if(lag==-1)break;
 }
 }
 }
}
