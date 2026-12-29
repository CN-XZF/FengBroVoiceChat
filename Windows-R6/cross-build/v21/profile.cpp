#include <QCoreApplication>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <cassert>
#include <sys/resource.h>
#include <unistd.h>
#include "Isolation.cpp"
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 int i=std::atoi(argv[1]);initialize();
 Model m(i,"ref.wav");Block b{};int n=blockSize(i);
 auto f=fopen("test.raw","rb");auto g=fopen((std::string(argv[2])+std::to_string(i)+".raw").c_str(),"wb");
 assert(f&&g);
 std::vector<double> times;
 std::clock_t start=std::clock();
 while(fread(b.data(),2,n,f)==size_t(n)){
 auto t=std::chrono::steady_clock::now();
 auto r=m.run(b);
 times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());
 fwrite(r.data(),2,n,g);
 }
 double cpu=double(std::clock()-start)*1000/CLOCKS_PER_SEC;
 fclose(f);fclose(g);
 std::sort(times.begin(),times.end());int late=0;
 for(auto t:times)late+=t>n/48.;
 struct rusage u;getrusage(RUSAGE_SELF,&u);
 long total,res;FILE *s=fopen("/proc/self/statm","r");assert(fscanf(s,"%ld%ld",&total,&res)==2);fclose(s);
 printf("%s %d %.2f %.2f %.2f %.3f %d\n",argv[2],i,cpu,res*sysconf(_SC_PAGESIZE)/1048576.,u.ru_maxrss/1024.,times[size_t(.99*times.size())],late);
}
