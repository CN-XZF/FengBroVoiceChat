#include "ChannelOverlap.h"
#include <array>
#include <vector>
#include <random>
#include <cassert>
#include <cstdio>
#include <ctime>
int main(){
 for(unsigned hz:{44100u,48000u}){
 std::mt19937 rng(113);
 std::normal_distribution<float> gen(0,.03);
 unsigned len=hz*4;
 std::array<std::vector<float>,8> in;
 for(auto &v:in){v.resize(2*len);for(auto &x:v)x=gen(rng);}
 const unsigned lag=hz/5;
 for(unsigned i=lag;i<len;++i)in[7][2*i]=in[7][2*i+1]=in[0][i-lag]*.32f;
 ChannelOverlap m;ChannelOverlap::Source channels[8];
 unsigned matched=0,errors=0,total=0; auto t=clock();
 for(unsigned offset=0;offset<len;){
 unsigned size=std::min(497u,len-offset);
 for(unsigned j=0;j<8;j++)channels[j]={1+j,in[j].data()+(j==7?2:1)*offset,j==7};
 m.process(channels,8,size,hz);
 if(offset>hz/3){total++;matched+=m.gain(8)<.1f;}
 for(unsigned j=0;j<7;j++)errors+=m.gain(1+j)<.99f;
 offset+=size;
 }
 printf("%u Hz, 8 tracks, 200 ms stereo copy: %u/%u matched, independent attenuations %u, %.2f ms/s\n",hz,matched,total,errors,250.*(clock()-t)/CLOCKS_PER_SEC);
 assert(matched>=.98*total && errors==0);
 m.process(channels,9,10,hz);assert(m.gain(8)==1);
 }
}
