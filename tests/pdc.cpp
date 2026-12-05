#include "Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
// Compensacao de latencia: faixa com A$H Tune 45 (latencia ~93 ms) e faixa sem efeito, com o mesmo audio,
// devem sair alinhadas. Sem PDC a faixa sem efeito saia ~4000 amostras adiantada.
int main(){using namespace ash;
 const double sr=44100;
 auto build=[&](bool pdcTrackA){auto e=std::make_unique<Engine>();e->rate=sr;
  std::mt19937 g(7);std::uniform_real_distribution<double> d(-.3,.3);
  std::vector<double> burst(size_t(sr*3),0.);for(size_t i=int(sr*1.0);i<size_t(sr*1.0)+3000;i++)burst[i]=d(g);
  for(int t=0;t<2;++t){Track tr{t==0?"voz":"beat"};Clip c;c.rate=sr;c.start=0;c.l=burst;c.r=burst;tr.clips.push_back(std::move(c));
   if(t==0&&pdcTrackA){tr.fx[0]=makeInsert(FX::PitchCorrection);tr.fx[0].amount=100;tr.fx[0].p[0]=10;tr.fx[0].p[1]=9;tr.fx[0].p[3]=100;prepareTune(tr.fx[0],sr);}
   e->tracks.push_back(std::move(tr));}
  return e;};
 auto renderSolo=[&](Engine& e,int solo){for(auto& t:e.tracks)t.solo=false;e.tracks[size_t(solo)].solo=true;e.seek(0);e.toggle();
  const int n=int(sr*2.8);std::vector<float> outv(static_cast<size_t>(n)),l(256),r(256);for(int o=0;o<n;o+=256){e.render(l.data(),r.data(),256);for(int i=0;i<256&&o+i<n;i++)outv[size_t(o+i)]=l[size_t(i)];}
  e.toggle();return outv;};
 auto firstEnergy=[&](const std::vector<float>& v){for(size_t i=0;i<v.size();++i)if(std::abs(v[i])>.02)return int(i);return -1;};
 auto e=build(true);
 const int latency=e->tracks[0].fx[0].tune.dsp->latencySamples();check(latency>1000,"latencia conhecida");
 auto voice=renderSolo(*e,0),beat=renderSolo(*e,1);
 const int a=firstEnergy(voice),b=firstEnergy(beat);
 check(a>0&&b>0,"ambas as faixas tocam");
 std::cerr<<"voz="<<a<<" beat="<<b<<" lat="<<latency<<"\n";check(std::abs(a-b)<=2,"Faixa com autotune e faixa sem efeito devem sair alinhadas (PDC)");
 check(std::abs(b-int(sr*1.0)-latency)<=2,"O conjunto e atrasado pela latencia maxima (cursor adiantado do som)");
 check(e->pdcLatencySamples()==latency,"A exportacao usa pdcLatencySamples() para descartar o atraso inicial e renderizar o fim");
 // Sem nenhum efeito com latencia nao ha atraso nenhum
 auto n=build(false);auto beat2=renderSolo(*n,1);check(std::abs(firstEnergy(beat2)-int(sr*1.0))<=1,"Sem latencia nao ha atraso");
 std::cout<<"PDC alignment test passed (latency "<<latency<<" samples)\n";
}
