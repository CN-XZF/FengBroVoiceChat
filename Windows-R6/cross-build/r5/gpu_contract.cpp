#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <cassert>
#include <cstdio>
#include "Isolation.cpp"
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);initialize();
 QTemporaryDir temp;assert(temp.isValid());
 Ort::Env env{ORT_LOGGING_LEVEL_ERROR,"test"};Ort::SessionOptions opts;
 opts.SetIntraOpNumThreads(1);opts.SetInterOpNumThreads(1);
 opts.AddConfigEntry("session.record_ep_graph_assignment_info","1");
 opts.EnableProfiling(temp.filePath("test").toStdString().c_str());
 Ort::Session session(env,asset(models[4]).toStdString().c_str(),opts);
 int cpu=0;
 for(const auto &part:session.GetEpGraphAssignmentInfo()){
  if(part.GetEpName()=="CPUExecutionProvider")cpu+=int(part.GetNodes().size());
 }
 assert(cpu>0);
 auto mem=Ort::MemoryInfo::CreateCpu(OrtArenaAllocator,OrtMemTypeDefault);
 PureVox normal(session,mem,nullptr,false),bound(session,mem,nullptr,true);
 std::array<short,480> pcm{},a{},b{};
 for(int j=0;j<10;j++){
  if(j==5){normal.reset();bound.reset();}
  for(int k=0;k<480;k++)pcm[k]=short(3200*std::sin(.033*(480*j+k)));
  normal.process(pcm.data(),a.data());bound.process(pcm.data(),b.data());assert(a==b);
 }
 assert(!bound.resident());
 Ort::AllocatorWithDefaultOptions allocator;
 QFile trace(QString::fromUtf8(session.EndProfilingAllocated(allocator).get()));assert(trace.open(QIODevice::ReadOnly));
 VoiceCompute::Trace counts;counts.read(trace.readAll());
 assert(counts.cpu>0&&counts.gpu==0);
 printf("ORT CPU-only control: %d assigned CPU nodes, %d CPU and %d GPU events; identical 10 frames including reset\n",cpu,counts.cpu,counts.gpu);
}
