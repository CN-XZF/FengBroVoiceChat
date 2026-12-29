#include <QCoreApplication>
#include "Isolation.h"
#include <array>
#include <cstdio>
#include <thread>
#include <algorithm>
#include <cassert>
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 for(int mode=1;mode<=5;mode++){
 Isolation worker(mode,"ref.wav",false);
 std::array<short,480> b{};
 auto *in=fopen("test.raw","rb");auto *out=fopen(("live"+std::to_string(mode)).c_str(),"wb");
 worker.process(b.data(),true,1);
 std::this_thread::sleep_for(std::chrono::milliseconds(800));
 auto next=std::chrono::steady_clock::now();
 for(int j=0;j<270;j++){
 assert(fread(b.data(),2,480,in)==480);
 worker.process(b.data(),false,1);
 fwrite(b.data(),2,480,out);
 next=std::chrono::steady_clock::now()+std::chrono::milliseconds(10);
 std::this_thread::sleep_until(next);
 }
 fclose(in);fclose(out);
 }
}
