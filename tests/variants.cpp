#include "Project.hpp"
#include "FactoryPresets.hpp"
#include <iostream>
#include <cstdlib>
void check(bool v,const char* msg){if(!v){std::cerr<<msg<<"\n";std::exit(1);}}
int main(){using namespace ash;
 // Complementary crossover: at 1:1 recombination must be transparent.
 auto f=makeInsert(FX::Multiband);for(int k=0;k<4;k++)f.bands[k].q=1;
 for(int i=0;i<44100;i++){float a=.5f*std::sin(i*.13f),b=.25f*std::sin(i*.22f),l=a,r=b;Engine::effect(f,l,r,44100);check(std::abs(l-a)<2e-6f&&std::abs(r-b)<2e-6f,"Multiband unity reconstruction");}
 f=makeInsert(FX::Multiband);for(int i=0;i<44100;i++){float l=.8f*std::sin(i*6.2831853f*70/44100),r=l;Engine::effect(f,l,r,44100);}check(f.mbGR[0]<-2&&f.mbGR[0]<f.mbGR[3],"Independent low-band gain reduction");
 auto pitch=makeInsert(FX::PitchCorrection);pitch.amount=100;pitch.p[0]=10;pitch.p[3]=0;double en=0;for(int i=0;i<44100;i++){float l=.3f*std::sin(i*6.2831853f*450/44100),r=l;Engine::effect(pitch,l,r,44100);check(std::isfinite(l)&&std::isfinite(r),"Pitch nonfinite");en+=l*l;}std::cout<<"Detected pitch "<<pitch.pitchHz<<" Hz, correction ratio "<<pitch.pitchRatio<<"\n";check(std::abs(pitch.pitchHz-450)<3&&pitch.pitchRatio<.99&&pitch.pitchRatio>.95&&en>100,"Pitch detection/correction");
 Project p;p.tracks.resize(1);p.tracks[0].fx[0]=factoryInsert(FX::Multiband,3);p.tracks[0].fx[0].bands[2].hz=6500;p.tracks[0].fx[1]=factoryInsert(FX::PitchCorrection,5);auto path=(std::filesystem::temp_directory_path()/"ash37-variants.ash45n").string();saveProject(path,p);auto q=loadProject(path);std::filesystem::remove(path);check(q.tracks[0].fx[0].type==FX::Multiband&&q.tracks[0].fx[0].bands[2].hz==6500&&q.tracks[0].fx[1].type==FX::PitchCorrection&&q.tracks[0].fx[1].p[1]==9,"New plugin roundtrip");
 std::cout<<"Multiband reconstruction, band-specific gain reduction, pitch analysis and project roundtrip passed\n";
}
