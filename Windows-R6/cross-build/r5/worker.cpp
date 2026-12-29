#include <QCoreApplication>
#include "Isolation.h"
#include <array>
#include <cstdio>
#include <thread>
#include <algorithm>
#include <cassert>
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 assert(Isolation::check(0,{}).isEmpty());
 assert(Isolation::check(3,"ref.wav").isEmpty());
 assert(!Isolation::check(3,"mix.raw").isEmpty());
 assert(!Isolation::check(1,{},true).isEmpty());
 for(int mode=1;mode<=5;mode++){
 Isolation worker(mode,"ref.wav",false);
 std::array<short,480> b;
 auto silent=[&]{return std::all_of(b.begin(),b.end(),[](short v){return v==0;});};
 FILE *in=fopen("mix.raw","rb");int audible=0;
 for(int i=0;i<300;i++){
 assert(fread(b.data(),2,480,in)==480);
 bool muted=i>=180&&i<200;
 auto wake=std::chrono::steady_clock::now()+std::chrono::milliseconds(10);
 worker.process(b.data(),muted,1);
 if(muted||i==200||(i==201&&mode<=3))assert(silent());
 audible+=!silent();
 std::this_thread::sleep_until(wake);
 }
 assert(audible>30);
 b.fill(1200);worker.process(b.data(),false,0);assert(b[0]==1200);
 b.fill(1200);worker.process(b.data(),false,2);assert(silent());
 fclose(in);printf("mode %d audible frames %d mute, reset and teardown OK\n",mode,audible);fflush(stdout);
 }
}
