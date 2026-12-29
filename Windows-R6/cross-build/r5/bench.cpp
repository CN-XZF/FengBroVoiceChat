#include "VoiceLatency.h"
#include <QCoreApplication>
#include <cstdio>
#include <cassert>
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 for(int i=0;i<=5;i++){
 auto msg=testVoiceLatency(i,"ref.wav",false,i==0?10:20,64000,!i);
 puts(msg.toUtf8().constData());fflush(stdout);
 assert(!msg.contains("失败") && msg.contains("P95") && (!i || msg.contains("/ 60")));
 }
}
