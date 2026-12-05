#include "Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
// A$H Tune 45 (motor nativo): o efeito tem latencia fixa (informada por latencySamples()).
// Em razao 1 a saida deve ser identica a entrada atrasada; com nota fora do tom deve corrigir.
int main(){using namespace ash;
 const double sr=44100.0,twoPi=2*3.141592653589793;
 // Nota ja afinada (440 Hz, dentro da zona morta do Humanize): razao exatamente 1 -> transparente.
 {
  auto unity=makeInsert(FX::PitchCorrection);unity.amount=100;unity.p[0]=10;unity.p[1]=9;unity.p[2]=0;unity.p[3]=100; /* Humanize alto = zona morta de 25 cents: nota ja afinada nao e tocada */
  check(unity.tune.dsp&&unity.tune.dsp->prepared(),"Motor A$H Tune 45 deve ser criado junto com o insert");
  const int latency=unity.tune.dsp->latencySamples();
  check(latency>0&&latency<int(sr*.25),"Latencia do motor deve ser informada e menor que 250 ms");
  const int n=int(sr*2);std::vector<float> tuneIn(static_cast<size_t>(n)),tuneOut(static_cast<size_t>(n));
  for(int i=0;i<n;i++){float x=.35f*std::sin(float(twoPi*440*i/sr));tuneIn[size_t(i)]=x;float l=x,r=x;Engine::effect(unity,l,r,sr);tuneOut[size_t(i)]=l;check(std::isfinite(l)&&std::isfinite(r),"Saida deve ser finita");}
  double err=0;int cnt=0;for(int i=latency+4096;i<n;i++){err+=std::abs(tuneOut[size_t(i)]-tuneIn[size_t(i-latency)]);++cnt;}
  check(err/cnt<2e-3,"Em razao 1 a saida deve ser a entrada atrasada pela latencia");
 }
 // Correcao forte de 450 Hz (monofonico) em direcao a A4 (440 Hz).
 {
  auto tuned=makeInsert(FX::PitchCorrection);tuned.amount=100;tuned.p[0]=8;tuned.p[1]=9;tuned.p[2]=0;tuned.p[3]=0;
  const int latency=tuned.tune.dsp->latencySamples();
  const int n=int(sr*3);std::vector<float> tuneOut(static_cast<size_t>(n));double energy=0;
  for(int i=0;i<n;i++){float x=.3f*std::sin(float(twoPi*450*i/sr));float l=x,r=x;Engine::effect(tuned,l,r,sr);check(std::isfinite(l)&&std::isfinite(r),"Pitch output finite");tuneOut[size_t(i)]=l;energy+=double(l)*l;}
  check(std::abs(tuned.pitchHz-450)<5,"Detector deve seguir 450 Hz");
  check(tuned.pitchRatio<.99&&tuned.pitchRatio>.94,"Razao deve corrigir em direcao a A4");
  check(energy>100,"Saida nao pode ser silenciosa");
  // Sem quedas (dropouts): janelas de 50 ms depois do periodo de latencia.
  double minRms=1e9;for(int s=latency+int(sr*.3);s+2205<=n;s+=2205){double e=0;for(int i=0;i<2205;i++)e+=double(tuneOut[size_t(s+i)])*tuneOut[size_t(s+i)];minRms=std::min(minRms,std::sqrt(e/2205));}
  check(minRms>.10,"Correcao nao pode criar quedas/picotes de audio");
  // Frequencia de saida por cruzamentos de zero na ultima 1 s ~= 440 Hz.
  int zc=0;for(int i=n-int(sr);i<n-1;i++)if(tuneOut[size_t(i)]<0&&tuneOut[size_t(i+1)]>=0)++zc;
  check(std::abs(zc-440)<=3,"Saida deve ficar proxima de 440 Hz");
 }
 // Copias de Insert (undo/exportacao) nao compartilham estado de audio.
 {
  auto a=makeInsert(FX::PitchCorrection);auto b=a;
  check(!b.tune.dsp,"Copia nao deve compartilhar o motor");
  float l=.1f,r=.1f;Engine::effect(b,l,r,48000.0);check(b.tune.dsp&&b.tune.dsp->sampleRate()==48000.0,"Motor deve ser criado sob demanda na taxa certa");
 }
 std::cout<<"A$H Tune 45 native pitch correction tests passed\n";
}
