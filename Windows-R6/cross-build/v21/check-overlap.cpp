#include "ChannelOverlap.h"
#define ChannelOverlap V2
#include "base/src/mumble/ChannelOverlap.h"
#undef ChannelOverlap
#include <random>
#include <cassert>
#include <cstdio>
#include <ctime>
#include <vector>
int main(){
 std::mt19937 g(93);std::normal_distribution<float> normal;
 unsigned matches=0,total=0;
 for(unsigned n=2;n<=8;n++){
 std::vector<float> data[8];
 unsigned hz=48000, len=hz*12;
 for(unsigned j=0;j<n;j++){
 auto &v=data[j];v.resize(len);
 for(unsigned i=0;i<len;i++){
 bool copy=(j==n-1||j==2)&&i<9*hz;
 unsigned lag=(j==2?77:164)*48;
 v[i]=normal(g)*(copy?.001f:.03f)*(1+j%2);
 if(copy&&i>lag) v[i]+=.28f*data[0][i-lag];
 }
 }
 V2 old;ChannelOverlap now;
 double t1=0,t2=0;
 for(unsigned k=0;k<len;k+=480){
 V2::Source a[8];ChannelOverlap::Source b[8];
 for(unsigned j=0;j<n;j++){a[j]={j+1,data[j].data()+k,false};b[j]={j+1,data[j].data()+k,false};}
 auto t=clock();old.process(a,n,480,hz);auto mid=clock();now.process(b,n,480,hz);auto end=clock();t1+=mid-t;t2+=end-mid;
 for(unsigned j=1;j<=n;j++){assert(old.gain(j)==now.gain(j)&&old.previous(j)==now.previous(j));matches+=now.gain(j)<1;total++;}
 }
 printf("%u tracks: %.3f -> %.3f ms/s\n",n,t1*1000/CLOCKS_PER_SEC/12,t2*1000/CLOCKS_PER_SEC/12);
 }
 printf("%u gain pairs identical, %u attenuated\n",total,matches);
}
