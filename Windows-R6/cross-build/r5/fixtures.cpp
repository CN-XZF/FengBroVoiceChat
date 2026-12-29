#include <QCoreApplication>
#include <QTemporaryFile>
#include <cassert>
#include <cstdio>
#include <cmath>
#include "VoiceEnrollment.h"
#include "Isolation.h"
#include "ComputeDevice.h"
#include "LoginVault.h"
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 using namespace VoiceEnrollment;
 short data[480]{};
 data[0]=123;assert(!capture(data)&&data[0]==123);
 privateMode=true;
 assert(capture(data)&&data[0]==0);
 begin();
 for(int i=0;i<300;i++){
 for(int j=0;j<480;j++)data[j]=short(4000*std::sin((i*480+j)*.073));
 assert(capture(data));
 for(auto sample:data)assert(!sample);
 }
 assert(progress()==300);QByteArray file=wav();assert(file.size()==288044);
 QTemporaryFile t;assert(t.open());assert(t.write(file)==file.size());t.flush();
 assert(Isolation::check(5,t.fileName()).isEmpty());assert(Isolation::check(3,t.fileName()).isEmpty());
 reset();assert(progress()==0&&wav().isEmpty());begin();
 for(int i=0;i<300;i++)capture(data);
 t.resize(0);t.seek(0);t.write(wav());t.flush();assert(!Isolation::check(5,t.fileName()).isEmpty());
 reset();privateMode=false;
 puts("WAV 48 kHz / 16 bit / mono / 3s; both models accept; silence rejected; capture suppression OK");
 using namespace VoiceCompute;
 Trace trace;trace.read(R"([{"cat":"Node","name":"conv_kernel_time","args":{"op_name":"Conv","provider":"DmlExecutionProvider"}},{"cat":"Node","name":"copy_kernel_time","args":{"op_name":"MemcpyToHost","provider":"DmlExecutionProvider"}},{"cat":"Node","name":"b_kernel_time","args":{"op_name":"Add","provider":"CPUExecutionProvider"}}])");
 assert(trace.gpu==1&&trace.cpu==1);
 std::vector<Adapter> cards{{0,"A",0},{2,"B",8192}};
 assert(select(cards,-1).index==2&&select(cards,0).index==0&&select(cards,1).index<0);
 puts("Synthetic DirectML trace counts, adapter selection OK");
 assert(LoginVault::key("host",1,"abc")!=LoginVault::key("HOST",1,"ABC"));
 assert(LoginVault::key("host",1,"abc")==LoginVault::key("HOST",1,"abc"));
 assert(LoginVault::key("host",1,"abc")!=LoginVault::key("host",2,"abc"));
 puts("Login target separation OK");
}
