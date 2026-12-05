#include "AshTune45.hpp"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
// A latencia informada por AshTune45::latencySamples() deve ser a latencia real (para alinhar o dry
// e para a DAW poder compensar), em varias taxas de amostragem. Tambem mede o custo de CPU.
int main(){
 for(double sr:{22050.0,44100.0,48000.0,96000.0}){
  ash::AshTune45 t;t.prepare(sr);ash::AshTune45::Params p;p.amount=1;t.setParams(p);
  std::mt19937 g(1);std::uniform_real_distribution<double> d(-.3,.3);
  const int N=int(sr*3);std::vector<double> src(static_cast<size_t>(N)),dst(static_cast<size_t>(N));
  const auto t0=std::chrono::steady_clock::now();
  for(int i=0;i<N;i++){src[static_cast<size_t>(i)]=d(g);double l=src[static_cast<size_t>(i)],r=l;t.process(l,r);check(std::isfinite(l)&&std::isfinite(r),"saida finita");dst[static_cast<size_t>(i)]=l;}
  const double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  const int L=t.latencySamples();double e=0,ref=0;
  for(int i=N/2;i<N;i++){const double x=src[static_cast<size_t>(i-L)],y=dst[static_cast<size_t>(i)];e+=(x-y)*(x-y);ref+=x*x;}
  check(std::sqrt(e/ref)<1e-3,"A latencia informada deve alinhar a saida com a entrada");
  std::cout<<"sr="<<sr<<" latencia="<<L<<" amostras ("<<1000.0*L/sr<<" ms) CPU="<<100.0*sec/(N/sr)<<"% de 1 nucleo\n";
 }
 std::cout<<"A$H Tune 45 latency alignment passed\n";
}
