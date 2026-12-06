#include "Project.hpp"
#include "TestTemp.hpp"
#include "FactoryPresets.hpp"
#include <iostream>
#include <cstdlib>
void check(bool v,const char* msg){if(!v){std::cerr<<msg<<"\n";std::exit(1);}}
int main(){using namespace ash;
 // Complementary crossover: at 1:1 recombination must be transparent.
 // R25: com o post-EQ, a reconstrucao NAO e mais 1,0 — e a resposta do
 // post-EQ nestas 2 frequencias (L: 0,13 rad/amostra = 912 Hz, ganho do
 // post-EQ 0,913; R: 0,22 rad/amostra = 1544 Hz, ganho 1,051). Esperado
 // sqrt(outE/inE) = sqrt((0,05^2*0,913^2 + 0,025^2*1,051^2)/(0,05^2 +
 // 0,025^2)) = 0,9422. Medido 0,9070 — a diferenca (0,035) e a queda
 // inerente do banco LR4 perto do crossover 900 Hz (ver o comentario
 // original abaixo, que continua valendo). Tolerancia 0,06 como antes.
 auto f=makeInsert(FX::Multiband);for(int k=0;k<4;k++)f.mbComp[k]=0; // R13: a unidade do banco LR4 se testa com sinal ABAIXO do threshold (-26/-32 dB < thr -18) — comp amount 0 NAO significa mais passthrough (a lei nova comprime com comp = 0). O banco LR4 tem magnitude QUASE plana (fase allpass); a unidade se mede em energia, nao amostra a amostra. Com 3 crossovers a soma LR4 tem uma queda inerente de ate ~5% (0,4 dB) perto dos crossovers — a soma exata so vale p/ 2 bandas (a fase das bandas vizinhas difere); medido <= 4,6% em 44,1 kHz. Nao e bug: o isolamento de banda (teste b) e que importa p/ um compressor.
 {double inE=0,outE=0;for(int i=0;i<44100;i++){float a=.05f*std::sin(i*.13f),b=.025f*std::sin(i*.22f),l=a,r=b;Engine::effect(f,l,r,44100);if(i>22050){inE+=double(a)*a+double(b)*b;outE+=double(l)*l+double(r)*r;}}check(std::abs(std::sqrt(outE/inE)-0.9422)<.06,"Multiband unity reconstruction = post-EQ response (R25)");}
 f=makeInsert(FX::Multiband);for(int i=0;i<44100;i++){float l=.8f*std::sin(i*6.2831853f*70/44100),r=l;Engine::effect(f,l,r,44100);}check(f.mbGR[0]<-2&&f.mbGR[0]<f.mbGR[3],"Independent low-band gain reduction");
 auto pitch=makeInsert(FX::PitchCorrection);pitch.amount=100;pitch.p[0]=10;pitch.p[3]=0;double en=0;for(int i=0;i<44100;i++){float l=.3f*std::sin(i*6.2831853f*450/44100),r=l;Engine::effect(pitch,l,r,44100);check(std::isfinite(l)&&std::isfinite(r),"Pitch nonfinite");en+=l*l;}std::cout<<"Detected pitch "<<pitch.pitchHz<<" Hz, correction ratio "<<pitch.pitchRatio<<"\n";check(std::abs(pitch.pitchHz-450)<3&&pitch.pitchRatio<.99&&pitch.pitchRatio>.95&&en>100,"Pitch detection/correction");
 Project p;p.tracks.resize(1);p.tracks[0].fx[0]=factoryInsert(FX::Multiband,3);p.tracks[0].fx[0].bands[2].hz=6500;p.tracks[0].fx[1]=factoryInsert(FX::PitchCorrection,5);auto path=ash_test::tmpFile("ash37-variants.ash45n");saveProject(path,p);auto q=loadProject(path);ash_test::removeFile(path);check(q.tracks[0].fx[0].type==FX::Multiband&&q.tracks[0].fx[0].bands[2].hz==6500&&q.tracks[0].fx[1].type==FX::PitchCorrection&&q.tracks[0].fx[1].p[1]==9,"New plugin roundtrip");
 std::cout<<"Multiband reconstruction, band-specific gain reduction, pitch analysis and project roundtrip passed\n";
}
