// Pitch detector: works at every sample rate, survives reset/snapshot restore, never produces NaN.
#include "Project.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace ash;
static double cents(double a,double b){return 1200.*std::log2(a/b);}
int main(){
 const double rates[]={22050,32000,44100,48000,88200,96000,192000};
 for(double sr:rates){
  for(int kind=0;kind<2;++kind){ // 0: sine 200 Hz, 1: harmonic "voice" 150 Hz
   const double f0=kind?150.:200.;auto f=makeInsert(FX::PitchCorrection);f.amount=100;f.p[0]=20;f.p[1]=0;f.p[2]=0;f.p[3]=0;
   double ph=0;int frames=0,det=0;double worst=0;
   for(int i=0;i<int(sr*1.5);++i){ph+=2*3.14159265358979*f0/sr;double x=0;if(kind){for(int h=1;h<=6;++h)x+=std::sin(h*ph)/h;x*=.2;}else x=.3*std::sin(ph);
    double l=x,r=x;Engine::effect(f,l,r,sr);assert(std::isfinite(l)&&std::isfinite(r));
    if(i>int(sr*.5)&&i%128==0){++frames;if(f.pitchHz>0){++det;worst=std::max(worst,std::abs(cents(f.pitchHz,f0)));}}}
   assert(det>=frames*.97);          // locked on after the analysis window has filled
   assert(worst<12.0);               // decimated YIN + parabolic refinement: within a few cents at every rate
  }}
 // Reset (playback start) clears the analysis state and tracking resumes
 {auto f=makeInsert(FX::PitchCorrection);double ph=0;auto feed=[&](int n){for(int i=0;i<n;++i){ph+=2*3.14159265358979*220/48000.;double x=.3*std::sin(ph),l=x,r=x;Engine::effect(f,l,r,48000);}};
  feed(48000);assert(std::abs(cents(f.pitchHz,220))<5);
  f.pitchHz=0;f.pitchBusy=false;f.pitchDecCount=0;f.pitchSince=0;f.pitchCount=0;f.pitchHold=0;f.pitchAccN=0;f.pitchAcc=0;f.pitchLag=0;feed(24000);assert(std::abs(cents(f.pitchHz,220))<5);}
 // Silence and noise: no NaN, no stuck pitch after the signal stops
 {auto f=makeInsert(FX::PitchCorrection);double ph=0;for(int i=0;i<48000;++i){ph+=2*3.14159265358979*220/48000.;double x=.3*std::sin(ph),l=x,r=x;Engine::effect(f,l,r,48000);}
  assert(f.pitchHz>0);for(int i=0;i<24000;++i){double l=0,r=0;Engine::effect(f,l,r,48000);assert(std::isfinite(l));}
  assert(f.pitchHz==0&&f.pitchTarget==1.);}                         // released after silence
 // An effect restored from an undo snapshot behaves exactly like the original
 {auto mk=[]{auto e=std::make_unique<Engine>();e->rate=48000;Track tr{"V"};Clip c;c.rate=48000;c.start=0;c.l.assign(48000,0.);
   for(size_t i=0;i<48000;++i)c.l.mut()[i]=.3*std::sin(i*2*3.14159265358979*450/48000.);c.r=c.l;tr.clips.push_back(std::move(c));
   tr.fx[0]=makeInsert(FX::PitchCorrection);tr.fx[0].amount=100;tr.fx[0].p[0]=8;tr.fx[0].p[1]=9;tr.fx[0].p[2]=0;tr.fx[0].p[3]=0;e->tracks.push_back(std::move(tr));return e;};
  auto A=mk();auto p=snapshotEngine(*A,120,4,4);assert(A->tracks[0].fx[0].aux.size()==4352&&p.tracks[0].fx[0].aux.empty());
  ensureDspBuffers(p);assert(p.tracks[0].fx[0].aux.size()==4352);
  auto B=std::make_unique<Engine>();B->rate=48000;B->tracks=p.tracks;B->master=p.master;
  std::vector<float> la(30000),ra(30000),lb(30000),rb(30000);A->toggle();B->toggle();
  for(int o=0;o<30000;o+=500){A->render(la.data()+o,ra.data()+o,500);B->render(lb.data()+o,rb.data()+o,500);}
  for(size_t i=0;i<la.size();++i)assert(la[i]==lb[i]);
  assert(std::abs(A->tracks[0].fx[0].pitchHz-450)<6);}
 std::cout<<"Pitch detector: all sample rates, reset, release and snapshot restore passed\n";
}
