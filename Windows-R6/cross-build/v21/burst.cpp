#include "Isolation.h"
#include <QCoreApplication>
#include <chrono>
#include <fstream>
#include <thread>
#include <array>
#include <cassert>
#include <cstdio>
using Frame=std::array<short,480>;
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 using namespace std::chrono_literals;
 for(int mode:{4,5,1,2,3}){
 Isolation worker(mode,"ref.wav",false);
 Frame b{};worker.process(b.data(),true,1);
 std::this_thread::sleep_for(1000ms);
 std::ifstream in("test.raw",std::ios::binary);
 std::ifstream ref("old"+std::to_string(mode)+".raw",std::ios::binary);
 const int block=mode==3?4:mode<3?2:1;
 std::array<Frame,64> x{},y{},r{};
 assert(in.read((char*)x.data(),sizeof x));assert(ref.read((char*)r.data(),sizeof r));
 int dropAt=32+block-1;
 for(int j=0;j<64;j++){
 y[j]=x[j];
 worker.process(y[j].data(),false,1);
 // Leave generous time except at the chosen boundary (two callbacks at once for PureVox).
 if(j!=dropAt-1)std::this_thread::sleep_for(35ms);
 }
 int bad=0;
 for(int j=0;j<64;j++){
 int idx=j-(2*block-1)-int(block==1&&j>dropAt);
 Frame expected=(idx<0||(block==1&&j==dropAt))?Frame{}:r[idx];
 bad+=expected!=y[j];
 }
 printf("mode %d unexpected frames %d/64\n",mode,bad);fflush(stdout);
 }
}
