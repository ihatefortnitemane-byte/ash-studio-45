#include "Project.hpp"
#include "TestTemp.hpp"
#include "FactoryPresets.hpp"
#include <iostream>
#include <cstdlib>
#include <cmath>
#include <complex>
#include <vector>
void check(bool v,const char* msg){if(!v){std::cerr<<msg<<"\n";std::exit(1);}}
using namespace ash;
static const double SR=44100;
// Roda um tom (seno) amostra a amostra; devolve o menor mbGR[b] (mais negativo)
// visto no ultimo quarto da duracao — o envelope oscila entre picos, e o minimo
// e o valor de regime (proximo do pico do tom).
static double minGRAt(Insert& f,double freq,double amp,double seconds,int b){
 const int n=int(seconds*SR);double mn=0;
 for(int i=0;i<n;i++){float s=float(amp*std::sin(6.283185307179586*freq*i/SR));float l=s,r=s;Engine::effect(f,l,r,SR);if(i>=n*3/4)mn=std::min(mn,f.mbGR[b]);}
 return mn;
}
int main(){
 // (a) unidade do banco LR4 + post-EQ (R25): sinal ABAIXO do threshold em
 // todas as bandas -> GR zero exato e magnitude = resposta do post-EQ. R18:
 // com a lei LIMITADA, comp amount 0 E passthrough (GR = 0 — ver (c2)); por
 // isso a unidade se testa com sinal quieto (-26 dB, abaixo do thr -18) e
 // comp = 0, como no R12. R25: o multiband NAO e mais plano com comp = 0 —
 // o post-EQ (ashMbPostEq: 65 Hz +4,9 dB, 280 Hz +4,1 dB, 700 Hz -2,3 dB,
 // 2800 Hz -1,6 dB, 1500 Hz +1,0 dB, R26: 180 Hz -1,2 dB Q 3,0) colore a saida de proposito. O teste
 // verifica a magnitude contra a resposta TEORICA do post-EQ (helper
 // postEqMag, mesma formula RBJ de coefficients() type 0): o banco LR4 de
 // 4 bandas tem magnitude QUASE plana (a soma exata do LR so vale p/ 2 bandas
 // — a fase das bandas vizinhas difere), entao a medida desvia da resposta
 // do post-EQ em ate ~5% (0,4 dB) perto dos crossovers. Medido <= 4,1% em
 // 44,1 kHz (pior caso 200/1000 Hz). Janela de 1 s = numero inteiro de ciclos
 // p/ todas as frequencias testadas, p/ nao medir erro de janela. GR zero
 // e exato.
 static auto postEqMag=[&](double f){
  std::complex<double> z=std::exp(std::complex<double>(0,-6.283185307179586*f/44100.0));
  std::complex<double> h=1.0;
  for(int k=0;k<6;k++){
   double w0=6.283185307179586*ashMbPostEq[k].hz/44100.0;
   double c0=std::cos(w0),a=std::sin(w0)/(2.0*std::max(0.1,ashMbPostEq[k].q));
   double A=std::pow(10.0,ashMbPostEq[k].gain/40.0);
   double b0=1+a*A,b1=-2*c0,b2=1-a*A,a0=1+a/A,a1=-2*c0,a2=1-a/A;
   std::complex<double> num=b0+b1*z+b2*z*z,den=a0+a1*z+a2*z*z;
   h*=num/den;
  }
  return std::abs(h);
 };
 {for(double freq:{50.,200.,500.,1000.,2000.,3100.,5000.,8000.,12000.}){
   auto f=makeInsert(FX::Multiband);for(int k=0;k<4;k++)f.mbComp[k]=0;
   double inE=0,outE=0;const int n=88200;
   for(int i=0;i<n;i++){float a=.05f*std::sin(6.2831853f*float(freq)*i/44100),l=a,r=a;Engine::effect(f,l,r,44100);if(i>=44100){inE+=double(a)*a;outE+=double(l)*l;}}
   double meas=std::sqrt(outE/inE),expct=postEqMag(freq);
   check(std::abs(meas-expct)<.06,"Multiband unity magnitude = post-EQ response (R25)");
   for(int b=0;b<4;b++)check(f.mbGR[b]==0,"Multiband unity GR zero");
  }
  std::cout<<"(a) unity below threshold OK (magnitude = post-EQ response R25)\n";}
 // (b) isolamento de banda: um seno numa banda so reduz aquela banda.
 {auto f=makeInsert(FX::Multiband);minGRAt(f,100,.8,2,0);
  check(f.mbGR[0]<-2,"Multiband 100Hz reduces band 1");
  check(f.mbGR[1]==0&&f.mbGR[2]==0&&f.mbGR[3]==0,"Multiband 100Hz leaves other bands alone");
  auto g=makeInsert(FX::Multiband);minGRAt(g,10000,.8,2,3);
  check(g.mbGR[3]<-2,"Multiband 10kHz reduces band 4");
  check(g.mbGR[0]==0&&g.mbGR[1]==0&&g.mbGR[2]==0,"Multiband 10kHz leaves other bands alone");
  std::cout<<"(b) band isolation OK (100 Hz -> band 1 "<<f.mbGR[0]<<" dB, 10 kHz -> band 4 "<<g.mbGR[3]<<" dB)\n";}
 // (c) lei de ganho (R18, LIMITADA — R12): GR = comp*min(over/head, 1);
 // thr -40, headroom 20, comp 10 dB. Sinal CONSTANTE (o envelope converge
 // exato — isola a lei da balistica, que o teste (e) cobre): -60 dB -> 0;
 // -30 dB (over 10) -> 10*10/20 = 5 dB; -10 dB (over 30) -> 10 dB (capado:
 // over/head = 1,5 -> min = 1). E um seno 100 Hz a -30 dB: o detector de PICO
 // (attack 20 ms) le ~0,68x do pico de um seno de 10 ms de periodo (nota R12)
 // -> over ~6,8 -> GR ~3,4 dB — comportamento correto de compressor.
 {auto law=[&](double amp){auto f=makeInsert(FX::Multiband);f.bands[0].gain=-40;f.bands[0].q=20;f.mbComp[0]=10;
   for(int i=0;i<88200;i++){float s=float(amp);float l=s,r=s;Engine::effect(f,l,r,SR);}return f.mbGR[0];};
  check(law(0.001)==0,"Multiband below threshold: no reduction");
  double half=law(0.0316);check(half<-4.8&&half>-5.2,"Multiband at over=10: GR 5 dB (limited law)");
  double full=law(0.316);check(full<-9.8&&full>-10.2,"Multiband at over=30: GR 10 dB (capped at comp)");
  auto s=makeInsert(FX::Multiband);s.bands[0].gain=-40;s.bands[0].q=20;s.mbComp[0]=10;
  double sg=minGRAt(s,100,.0316,2,0);check(sg<-2.5&&sg>-4.5,"Multiband sine at -30 dB: partial reduction (~3.4 dB, peak detector reads 0.68x)");
  std::cout<<"(c) gain law OK (constant: 0 / "<<half<<" / "<<full<<" dB; sine 100 Hz "<<sg<<" dB)\n";}
 // (c2) comp amount 0 NAO comprime (o coracao da R18, inverso da R13): na lei
 // LIMITADA, GR = comp*min(over/head, 1) — com comp = 0, GR = 0 sempre e a
 // saida = entrada (passthrough). Thr -40, headroom 20, comp 0. Constante
 // -30 dB (over 10) -> GR 0; -10 dB (over 30) -> GR 0. E nao ha teto de saida:
 // uma constante de 0 dB e uma de +20 dB saem no proprio nivel (razao ~10x).
 // E por isso o WILL precisa dos comps CALIBRADOS por banda (12,8/21,6/14,2/
 // 9,7 dB — ver (h)): o valor 0 do arquivo WILL.aupreset e incompativel com
 // a lei limitada, e a medicao A/B na vocal real prova que a lei limitada
 // com esses comps e a que mais se aproxima do AU. O enigma "comp = 0 no
 // arquivo" continua aberto (ver ASH45-PATCH-NOTES-ROUND20.txt).
 {auto law0=[&](double amp){auto f=makeInsert(FX::Multiband);f.bands[0].gain=-40;f.bands[0].q=20;f.mbComp[0]=0;
   for(int i=0;i<88200;i++){float s=float(amp);float l=s,r=s;Engine::effect(f,l,r,SR);}return f.mbGR[0];};
  double g1=law0(0.0316);check(g1==0,"Multiband comp=0 at over=10: GR 0 (limited law)");
  double g2=law0(0.316);check(g2==0,"Multiband comp=0 at over=30: GR 0 (limited law)");
  auto outAmp=[&](double amp){auto f=makeInsert(FX::Multiband);f.bands[0].gain=-40;f.bands[0].q=20;f.mbComp[0]=0;
   double acc=0;int cnt=0;for(int i=0;i<88200;i++){float s=float(amp);float l=s,r=s;Engine::effect(f,l,r,SR);if(i>=66150){acc+=std::abs(double(l));cnt++;}}return acc/cnt;};
  double o1=outAmp(1.0),o2=outAmp(10.0);
  check(std::abs(o1-1.0)<0.01&&std::abs(o2-10.0)<0.05,"Multiband comp=0 passthrough (0 dB and +20 dB in come out at their own level)");
  check(o2/o1>9.0&&o2/o1<11.0,"Multiband comp=0 has no output ceiling (20 dB in -> 20 dB out)");
  std::cout<<"(c2) comp=0 passthrough OK (GR "<<g1<<" / "<<g2<<" dB; out 0dB="<<o1<<", +20dB="<<o2<<")\n";}
 // (d) reconstrucao: sinal de banda larga ABAIXO do threshold reproduz a entrada
 // em energia (R18: com a lei limitada, comp 0 E passthrough — ver (a)/(c2)).
 // R25: o post-EQ esta incluido (a saida NAO e mais a entrada pura) — o
 // ratio medido e 0,9953 (-0,04 dB; R25: 0,9984 — a 6a banda do R26, 180 Hz
 // senos (+1,12/-0,40/-0,57/-0,04 dB) e quase cancelado pela queda inerente
 // do banco LR4 perto dos crossovers 900/4000 Hz. A tolerancia de 6% (a
 // mesma do (a)) continua valendo — o que o teste trava e que o banco +
 // post-EQ nao desmontam a energia de banda larga.
 {auto f=makeInsert(FX::Multiband);for(int k=0;k<4;k++)f.mbComp[k]=0;
  double inE=0,outE=0;const int n=88200;
  for(int i=0;i<n;i++){float a=float(.05*std::sin(6.2831853f*100*i/44100)+.05*std::sin(6.2831853f*1000*i/44100)+.05*std::sin(6.2831853f*4000*i/44100)+.05*std::sin(6.2831853f*9000*i/44100)),l=a,r=a;Engine::effect(f,l,r,44100);if(i>=44100){inE+=double(a)*a;outE+=double(l)*l;}}
  check(std::abs(std::sqrt(outE/inE)-1)<.06,"Multiband broadband reconstruction");
  std::cout<<"(d) broadband reconstruction OK (ratio "<<std::sqrt(outE/inE)<<")\n";}
 // (e) balistica (R18): o detector e de PICO (R12) — one-pole com as constantes
 // de attack/release dos knobs (1x, nao 3x). Sinal CONSTANTE (DC 0,5 = -6 dB)
 // p/ o envelope convergir exato, sem a oscilacao de um seno: com os defaults
 // (thr -18, head 30, comp 6), rajada de 1,5 s (t=0,1..1,6): 20 ms apos o
 // inicio o envelope subiu a ~63% (1-exp(-1)) -> GR ~-1,5; 250 ms -> envelope
 // ~100% -> regime GR = 6*12/30 = -2,4 dB; off+40 ms -> envelope decaiu a
 // ~37% (exp(-1)) -> GR ~-0,8; off+240 ms -> envelope ~0 -> GR 0; off+600 ms
 // -> GR 0. Valores medidos com o codigo R18 (probe r18_probe.cpp).
 {auto f=makeInsert(FX::Multiband);double gr20ms=0,gr250ms=0,grSet=0,grOff40=0,grOff240=0,grOff600=0;
  for(int i=0;i<int(2.5*SR);i++){double t=i/SR;float s=0;if(t>=.1&&t<1.6)s=0.5f;float l=s,r=s;Engine::effect(f,l,r,SR);
   if(i==int(.12*SR))gr20ms=f.mbGR[0];if(i==int(.35*SR))gr250ms=f.mbGR[0];if(i==int(1.4*SR))grSet=f.mbGR[0];
   if(i==int(1.64*SR))grOff40=f.mbGR[0];if(i==int(1.84*SR))grOff240=f.mbGR[0];if(i==int(2.2*SR))grOff600=f.mbGR[0];}
  check(gr20ms<-1.0&&gr20ms>-2.0,"Multiband peak attack at +20ms (~-1.5 dB)");
  check(gr250ms<-2.2&&gr250ms>-2.6,"Multiband peak settled by +250ms (~-2.4 dB)");
  check(grSet<-2.2&&grSet>-2.6,"Multiband peak settled (~-2.4 dB)");
  check(grOff40<-0.4&&grOff40>-1.2,"Multiband peak release at off+40ms (~-0.8 dB)");
  check(std::abs(grOff240)<0.5,"Multiband peak released by off+240ms");
  check(std::abs(grOff600)<0.5,"Multiband peak released by off+600ms");
  std::cout<<"(e) ballistics OK (20ms "<<gr20ms<<", 250ms "<<gr250ms<<", settled "<<grSet<<", off+40ms "<<grOff40<<", off+240ms "<<grOff240<<", off+600ms "<<grOff600<<" dB)\n";}
 // (f) determinismo: dois renders identicos sao bit-identicos.
 {auto mk=[](){auto f=makeInsert(FX::Multiband);applyAshMbPreset(f,ashMbWill);return f;};
  std::vector<double> in(44100),o1(44100),o2(44100);
  for(int i=0;i<44100;i++)in[i]=.2*std::sin(6.2831853*100*i/44100)+.15*std::sin(6.2831853*800*i/44100)+.1*std::sin(6.2831853*3000*i/44100)+.08*std::sin(6.2831853*9000*i/44100);
  auto run=[&](Insert f,std::vector<double>& out){for(int off=0;off<44100;off+=512){int c=std::min(512,44100-off);std::vector<double> l(in.begin()+off,in.begin()+off+c),r=l;Engine::effectBlock(f,l.data(),r.data(),c,44100);for(int j=0;j<c;j++)out[off+j]=l[j];}};
  auto f1=mk(),f2=mk();run(f1,o1);run(f2,o2);
  for(int i=0;i<44100;i++)check(o1[i]==o2[i],"Multiband determinism");
  check(f1.mbGR==f2.mbGR,"Multiband determinism (GR state)");
  std::cout<<"(f) determinism OK (bit-identical, WILL preset)\n";}
 // (g) bypass pula o processamento de verdade.
 {auto f=makeInsert(FX::Multiband);applyAshMbPreset(f,ashMbWill);f.bypass=true;
  std::vector<double> l(4096),r(4096),in(4096);
  for(int i=0;i<4096;i++){in[i]=.3*std::sin(6.2831853*440*i/44100);l[i]=in[i];r[i]=in[i];}
  Engine::effectBlock(f,l.data(),r.data(),4096,44100);
  for(int i=0;i<4096;i++)check(l[i]==in[i]&&r[i]==in[i],"Multiband bypass passthrough");
  std::cout<<"(g) bypass OK (bit-identical to input)\n";}
 // (h) preset WILL: valores EXATOS decodificados do WILL.aupreset (R13) + factoryInsert id 5.
 // R20: thresholds/crossovers/headroom/attack/release/pre/post/EQ sao os valores
 // do arquivo (inalterados); o COMP e a calibracao da lei limitada, por banda
 // (18,5/27,2/15,5/9,7 dB — ver o comentario em ashMbWill), NAO o 0 do arquivo.
 {auto f=makeInsert(FX::Multiband);applyAshMbPreset(f,ashMbWill);
  check(f.bands[0].gain==-68.91&&f.bands[1].gain==-53.97&&f.bands[2].gain==-51.33&&f.bands[3].gain==-51.84,"WILL thresholds (file)");
  check(f.bands[0].hz==200&&f.bands[1].hz==900&&f.bands[2].hz==4000,"WILL crossovers (file)");
  check(f.bands[0].q==30&&f.mbComp[0]==18.5&&f.mbComp[1]==27.2&&f.mbComp[2]==15.5&&f.mbComp[3]==9.7&&f.mbEq[0]==0&&f.p[0]==20&&f.p[1]==40&&f.p[2]==0&&f.p[3]==0,"WILL globals (comp per band, calibrated R20)");
  auto w=factoryInsert(FX::Multiband,5);
  // factoryInsert passa por floats (Preset::values): -68.91 vira float(-68.91)
  // (~-68.910004) — comparar com tolerancia, nao == exato.
  check(std::abs(w.bands[0].gain+68.91)<0.001&&std::abs(w.bands[3].gain+51.84)<0.001&&std::abs(w.mbComp[0]-18.5)<0.01&&std::abs(w.mbComp[1]-27.2)<0.01&&w.bands[1].hz==900,"factoryInsert WILL");
  std::cout<<"(h) WILL preset OK (thr -68.91/-53.97/-51.33/-51.84, xover 200/900/4000, head 30, comp 18.5/27.2/15.5/9.7)\n";}
 // (i) roundtrip v17: mbComp/mbEq sobrevivem ao save/load.
 {Project p;p.tracks.resize(1);p.tracks[0].fx[0]=factoryInsert(FX::Multiband,5);
  auto path=ash_test::tmpFile("ash37-multiband.ash45n");saveProject(path,p);auto q=loadProject(path);ash_test::removeFile(path);
  const auto& f=q.tracks[0].fx[0];
  check(f.type==FX::Multiband&&std::abs(f.bands[0].gain+68.91)<0.001&&f.bands[1].hz==900&&std::abs(f.mbComp[0]-18.5)<0.01&&std::abs(f.mbComp[1]-27.2)<0.01&&f.mbEq[3]==0&&f.p[3]==0,"Multiband v17 roundtrip"); // ganho/comp passam por float no save/load: tolerancia
  std::cout<<"(i) v17 project roundtrip OK\n";}
 // (j) migracao v16 -> v17 (fixture gerado com o codigo pre-R12: q=ratio, amount=makeup).
 {auto old=loadProject(ash_test::sourceFile(__FILE__,"fixtures/old_multiband_v16.ash45n"));
  const auto& f=old.tracks[0].fx[0];
  check(f.type==FX::Multiband,"v16 fixture is Multiband");
  check(f.bands[0].q==30&&f.bands[1].q==30&&f.bands[2].q==30&&f.bands[3].q==30,"v16 migration headroom 30");
  check(f.mbComp[0]==12&&f.mbComp[2]==12,"v16 migration comp 12 (old ratio > 1)");
  check(f.mbEq[0]==0&&f.p[2]==0&&f.p[3]==3&&f.amount==0,"v16 migration post-gain = old amount");
  std::cout<<"(j) v16 -> v17 migration OK (headroom 30, comp 12, post-gain 3)\n";}
 // (k) R14: o threshold -68.91 do WILL sobrevive a automacao e ao save/load
 // com threshold abaixo de -80 dB. Antes: applyAutomation() clampava o
 // threshold do Multiband em -60 dB (Engine.hpp) e o load de projeto rejeitava
 // (finite() -80) qualquer banda/automacao abaixo de -80 dB. Lane do threshold:
 // slot 0, banda 0, j=1 -> target 52+0*24+0*3+1 = 53.
 {Track t;t.fx[0]=factoryInsert(FX::Multiband,5);
  t.automation.push_back({53,{{0.0,-68.91}}});
  applyAutomation(t,0.0);
  check(std::abs(t.fx[0].bands[0].gain+68.91)<0.001,"Automation keeps WILL B1 threshold -68.91");
  Track t2;t2.fx[0]=makeInsert(FX::Multiband);
  t2.automation.push_back({53,{{0.0,-120.0}}});
  applyAutomation(t2,0.0);
  check(std::abs(t2.fx[0].bands[0].gain+120.0)<0.001,"Automation allows threshold down to -120");
  Project p;p.tracks.resize(1);p.tracks[0].fx[0]=makeInsert(FX::Multiband);
  p.tracks[0].fx[0].bands[0].gain=-100.0;
  p.tracks[0].automation.push_back({53,{{0.0,-100.0}}});
  auto path=ash_test::tmpFile("ash37-multiband-r14.ash45n");saveProject(path,p);auto q=loadProject(path);ash_test::removeFile(path);
  check(std::abs(q.tracks[0].fx[0].bands[0].gain+100.0)<0.001&&std::abs(q.tracks[0].automation[0].points[0].value+100.0)<0.001,"Project roundtrip keeps threshold -100 (band + automation)");
  std::cout<<"(k) automation + project keep deep thresholds OK (-68.91 survives, -120 allowed, -100 roundtrips)\n";}
 // (l) R20: o piso de threshold -53 dB (ashMbEffThr, R15-R17) continua REMOVIDO
 // e a lei e a LIMITADA + detector de PICO (R18). Sinal: 4 senos constantes
 // nos niveis RMS da vocal seca inferida (-29.38/-20.44/-22.00/-29.97 dBFS,
 // 100/500/2000/6000 Hz), 3 s, media do mbGR no ultimo 1 s. Valores medidos
 // com o codigo R20: B1 -18,50 (= -comp, CAPADO: over >= headroom), B2 -27,20
 // (= -comp, CAPADO), B3 ~-14,9, B4 ~-6,7. E a prova de que NAO ha piso: o
 // mesmo seno 100 Hz com thr -68.91 (WILL) da -18,50 dB e com thr -53,0 da
 // ~-16,1 dB — DIFERENTES (com o piso do R17, os dois davam o mesmo valor,
 // porque -68,91 era elevado a -53). Sem piso, o threshold da banda vale direto.
 {auto f=makeInsert(FX::Multiband);applyAshMbPreset(f,ashMbWill);
  const double rmsDb[4]={-29.38,-20.44,-22.00,-29.97};
  const double fr[4]={100.,500.,2000.,6000.};
  const int n=int(3.0*SR),B=512;double sum[4]={0,0,0,0};long cnt=0;
  std::vector<double> l(B),r(B);
  for(int off=0;off+B<=n;off+=B){
   for(int j=0;j<B;j++){double t=(off+j)/SR,s=0;
    for(int b=0;b<4;b++)s+=std::pow(10.,rmsDb[b]/20.)*std::sqrt(2.)*std::sin(6.283185307179586*fr[b]*t);
    l[j]=s;r[j]=s;}
   Engine::effectBlock(f,l.data(),r.data(),B,SR);
   if(off>=int(2.0*SR)){for(int b=0;b<4;b++)sum[b]+=f.mbGR[b];cnt++;}
  }
  double gr[4];for(int b=0;b<4;b++)gr[b]=sum[b]/cnt;
  check(gr[0]>-19.5&&gr[0]<-17.5,"R20 B1 GR capped at -comp (-18.5 dB)");
  check(gr[1]>-28.2&&gr[1]<-26.2,"R20 B2 GR capped at -comp (-27.2 dB)");
  check(gr[2]>-16.0&&gr[2]<-13.5,"R20 B3 GR (~-14.9 dB)");
  check(gr[3]>-8.5&&gr[3]<-5.0,"R20 B4 GR (~-6.7 dB)");
  // Sem piso: thr -68.91 (WILL) != thr -53.0 no mesmo sinal (100 Hz).
  auto gr100=[&](double thrB1){auto x=makeInsert(FX::Multiband);applyAshMbPreset(x,ashMbWill);x.bands[0].gain=thrB1;
   double s=0;long c=0;std::vector<double> ll(B),rr(B);
   for(int off=0;off+B<=n;off+=B){for(int j=0;j<B;j++){double t=(off+j)/SR;double v=std::pow(10.,-29.38/20.)*std::sqrt(2.)*std::sin(6.283185307179586*100.*t);ll[j]=v;rr[j]=v;}
    Engine::effectBlock(x,ll.data(),rr.data(),B,SR);if(off>=int(2.0*SR)){s+=x.mbGR[0];c++;}}return s/c;};
  double a1=gr100(-68.91),a2=gr100(-53.0);
  check(std::abs(a1-a2)>2.0,"R18 no floor: thr -68.91 differs from thr -53.0");
  std::cout<<"(l) R20 limited law + no floor OK (GR B1 "<<gr[0]<<", B2 "<<gr[1]<<", B3 "<<gr[2]<<", B4 "<<gr[3]<<" dB; -68.91 vs -53: "<<a1<<" vs "<<a2<<" dB)\n";}
 // (m) R20: lei LIMITADA + detector de PICO em sinal DINAMICO (vocal-like) vs
 // os GRs medidos do AU (14.13 / 18.75 / 14.60 / 7.74 dB). Mesmo sinal e
 // protocolo do R16/R17 (gerado por banda, RMS calibrado p/ o nivel seco
 // inferido: B1 -27.96, B2 -19.06, B3 -20.94, B4 -30.70 dBFS; GR por
 // banda via banco LR4). Valores medidos com a lei limitada + pico e os
 // comps R20 (18,5/27,2/15,5/9,7): B1 ~18,9, B2 ~23,8, B3 ~14,1,
 // B4 ~7,8 dB (estimados da inclinacao comp->GR in-test R18->R19; o R19
 // media 21,00/22,55/13,85/8,29 dB com os comps 20,7/25,4/15,1/10,8).
 // O sinal in-test e mais "pico" que a vocal real, entao os GRs aqui saem
 // MAIORES que os da vocal real em B1/B2 (no R19: in-test 21,00/22,55 vs
 // real 15,97/18,10) — o que o teste trava e o comportamento medido, nao
 // os alvos do AU (protecao contra regressao); a validacao real e o
 // re-export do Ricardo (ancoras 0.3.30 + 0.3.31 + fatores de transferencia).
 {const double dryDb[4]={-27.96,-19.06,-20.94,-30.70};
  const double fr[4]={100.,500.,2000.,6000.};
  const double dur=12.0;const int N=int(dur*SR);
  unsigned seed=2024;auto rnd=[&](){seed=seed*1664525u+1013904223u;return (seed>>8)/16777216.0;};
  std::vector<double> gate(N,0.0),cons(N,0.0);
  int pos=int(1.0*SR);
  while(pos<N){int burst=int((0.04+0.08*rnd())*SR);double amp=0.3+0.7*rnd();
   int bl=std::min(burst,N-pos);
   for(int i=0;i<bl;i++){double e=i<88?i/88.0:1.0;e*=1.0-0.25*i/std::max(1,bl);gate[pos+i]=amp*e;}
   int nch=1+int(rnd()*2);
   for(int k=0;k<nch;k++){int cl=int((0.02+0.04*rnd())*SR);int cs=pos+int(rnd()*std::max(1,bl-cl));for(int i=0;i<cl&&cs+i<N;i++)cons[cs+i]=1.0;}
   pos+=burst+int((0.15+0.35*rnd())*SR);}
  // cada banda: seno no centro (+ ruido em B4), gated; B1/B2 somem nas
  // consoantes, B3/B4 ganham friccao. RMS de cada banda calibrado p/ dryDb.
  std::vector<double> in(N,0.0);
  {std::vector<double> bandSig[4];
   double lp=0,hp=0,prevN=0,ph=0;
   for(int b=0;b<4;b++)bandSig[b].assign(N,0.0);
   for(int i=0;i<N;i++){double t=i/SR;double f0=120.0*(1.0+0.02*std::sin(6.2831853*5.0*t));ph+=6.2831853*f0/SR;
    double nz=2.0*rnd()-1.0;lp+=0.15*(nz-lp);hp=0.02*(hp+nz-prevN);prevN=nz;
    bandSig[0][i]=std::sin(ph)*gate[i]*(1.0-cons[i]);
    bandSig[1][i]=std::sin(4.0*ph+0.7)*gate[i]*(1.0-cons[i]);
    bandSig[2][i]=std::sin(16.0*ph+1.4)*gate[i]*(1.0-cons[i])+0.3*hp*gate[i]*cons[i];
    bandSig[3][i]=std::sin(48.0*ph+2.1)*gate[i]+0.9*hp*gate[i]*cons[i]+0.07*std::sin(48.0*ph+2.1)+0.01*lp;}
   for(int b=0;b<4;b++){double e=0;for(double v:bandSig[b])e+=v*v;e=std::sqrt(e/N);
    double g=std::pow(10.,dryDb[b]/20.0)/std::max(e,1e-12);
    for(int i=0;i<N;i++)in[i]+=bandSig[b][i]*g;}}
  auto f=makeInsert(FX::Multiband);applyAshMbPreset(f,ashMbWill);
  std::vector<double> out(N,0.0);const int B=512;std::vector<double> l(B),r(B);
  for(int off=0;off+B<=N;off+=B){for(int j=0;j<B;j++){l[j]=r[j]=in[off+j];}
   Engine::effectBlock(f,l.data(),r.data(),B,SR);
   for(int j=0;j<B;j++)out[off+j]=l[j];}
  // split LR4 (mesmo banco do plugin) p/ medir o GR por banda (Welch ~ RMS)
  auto splitLR4=[&](const std::vector<double>& x){
   std::array<Band,12> xs;double fc[3]={200.,900.,4000.};
   for(int c=0;c<3;c++)for(int k=0;k<4;k++){xs[c*4+k].hz=fc[c];coefficients(xs[c*4+k],SR,(k%4<2)?4:3);}
   std::vector<std::vector<double>> bands(4,std::vector<double>(x.size(),0.0));
   for(size_t i=0;i<x.size();i++){double rem=x[i];double bnd[4]={0,0,0,0};
    for(int c=0;c<3;c++){double v=rem;v=filter(xs[c*4+0],v,0);v=filter(xs[c*4+1],v,0);bnd[c]=v;
     rem=filter(xs[c*4+2],rem,0);rem=filter(xs[c*4+3],rem,0);}
    bnd[3]=rem;for(int b=0;b<4;b++)bands[b][i]=bnd[b];}
   return bands;};
  auto bi=splitLR4(in),bo=splitLR4(out);
  double gr[4];
  for(int b=0;b<4;b++){double ei=0,eo=0;for(int i=0;i<N;i++){ei+=bi[b][i]*bi[b][i];eo+=bo[b][i]*bo[b][i];}
   gr[b]=10*std::log10(ei/std::max(eo,1e-30));}
  // Faixas = valores medidos com a lei limitada + detector de pico (R20)
  // neste sinal (B1 ~18.9, B2 ~23.8, B3 ~14.1, B4 ~7.8) +- ~1,5 dB. R25:
  // medido com o post-EQ: B1 17.96, B2 23.54, B3 14.09, B4 7.85 dB — B1 cai
  // ~1,1 dB (o boost do sub levanta a saida de B1) e os demais quase nao
  // mudam; todos dentro das faixas. O sinal in-test e mais "pico" que o do
  // harness/pseudo-dry; o que o teste trava e que a lei limitada + pico esta
  // no lugar e perto dos alvos do AU (com o detector por janela do R17,
  // B1/B2 caiam p/ ~11,1/~16,4 dB aqui — e na vocal real desabavam p/
  // 2,9/9,3 dB, porque a janela e diluida pelos gaps).
  check(gr[0]>17.5&&gr[0]<20.5,"R20 dynamic B1 GR (limited law + peak, in-test signal)");
  check(gr[1]>22.3&&gr[1]<25.3,"R20 dynamic B2 GR (limited law + peak, in-test signal)");
  check(gr[2]>12.6&&gr[2]<15.6,"R20 dynamic B3 GR (limited law + peak, in-test signal)");
  check(gr[3]>6.3&&gr[3]<9.3,"R20 dynamic B4 GR (limited law + peak, in-test signal)");
  std::cout<<"(m) R20 limited law + peak detector on dynamic signal OK (GR B1 "<<gr[0]<<", B2 "<<gr[1]<<", B3 "<<gr[2]<<", B4 "<<gr[3]<<" dB; AU targets 14.13/18.75/14.60/7.74)\n";}
 std::cout<<"Multiband (Ash Multiband / AUMultibandCompressor model) passed\n";
}
