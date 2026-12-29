#include <QCoreApplication>
#include <chrono>
#include <cstdio>
#include <cassert>
#include "Isolation.cpp"
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);initialize();
 for(int i:{4,5,1,2,3}){
 assert(Isolation::check(i,"ref.wav").isEmpty());
 Model m(i,"ref.wav");Block b{};int n=blockSize(i);
 auto f=fopen("test.raw","rb");auto g=fopen(("out"+std::to_string(i)).c_str(),"wb");
 std::vector<double> times;
 while(fread(b.data(),2,n,f)==size_t(n)){
 auto t=std::chrono::steady_clock::now();
 auto r=m.run(b);
 times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());
 fwrite(r.data(),2,n,g);
 }
 fclose(f);fclose(g);m.reset();
 std::sort(times.begin(),times.end());double total=0;int late=0;
 for(auto t:times){total+=t;if(t>n/48.)late++;}
 printf("mode %d: %.3f RTF; p99 %.3f ms, late %d/%zu\n",i,total/10000,times[size_t(.99*times.size())],late,times.size());fflush(stdout);
 }
}
