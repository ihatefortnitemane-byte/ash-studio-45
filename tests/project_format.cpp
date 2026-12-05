#include "Project.hpp"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
// Formato v14: audio em float32 com pool sem duplicatas (clipes copiados/mono nao duplicam amostras) e
// limite de memoria configuravel. Projetos antigos (v13, double) continuam abrindo.
int main(){using namespace ash;
 namespace fs=std::filesystem;
 const auto dir=fs::temp_directory_path();const auto path=(dir/"ash_project_format_test.ash45n").string();
 const size_t N=44100*20; // 20 s
 // --- gravacao
 Project p;p.bpm=111;
 std::vector<double> l(N),r(N);for(size_t i=0;i<N;i++){l[i]=.4*std::sin(double(i)*.011)+.1*std::sin(double(i)*.23);r[i]=.3*std::cos(double(i)*.017);}
 Track a{"Voz"};Clip c;c.name="take";c.rate=44100;c.start=1.5;c.l=l;c.r=r;a.clips.push_back(c);
 Clip copy=a.clips[0];copy.start=30;a.clips.push_back(copy);           // copia/cola: mesmo buffer
 Track b{"Mono"};Clip m;m.name="mono";m.rate=44100;m.start=0;m.l=l;m.r=m.l;b.clips.push_back(m);   // mono salvo como estereo
 Track d{"Mono2"};Clip m2;m2.name="mono2";m2.rate=44100;m2.start=0;m2.l=std::vector<double>(l);m2.r=std::vector<double>(l);d.clips.push_back(m2); // buffers distintos, conteudo igual
 p.tracks={a,b,d};
 saveProject(path,p);
 const auto bytes=fs::file_size(path);
 const double naive=double(N)*2*8*(2+1+1);   // o que o formato antigo gravava: 4 clipes estereo em double
 std::cout<<"arquivo: "<<bytes/1e6<<" MB (formato antigo: ~"<<naive/1e6<<" MB)\n";
 check(double(bytes)<naive/7.0,"v14 deve ser ~8x menor aqui: float32 (2x) + copias e canais iguais sem duplicar (4x)");
 // --- leitura
 auto q=loadProject(path);
 check(q.tracks.size()==3&&q.tracks[0].clips.size()==2&&std::abs(q.bpm-111)<1e-9,"estrutura preservada");
 const auto& x=q.tracks[0].clips[0];
 check(x.l.size()==N&&x.r.size()==N&&std::abs(x.start-1.5)<1e-12,"tamanho e posicao preservados");
 double err=0;for(size_t i=0;i<N;i++)err=std::max({err,std::abs(x.l[i]-l[i]),std::abs(x.r[i]-r[i])});
 check(err<1e-6,"audio preservado (precisao float32)");
 check(q.tracks[0].clips[1].l.id()==x.l.id(),"copias de clipe continuam compartilhando o mesmo buffer (memoria)");
 check(q.tracks[1].clips[0].l.id()==q.tracks[1].clips[0].r.id(),"mono continua compartilhando l/r");
 check(q.tracks[2].clips[0].l.id()==q.tracks[2].clips[0].r.id(),"l/r identicos viram um so buffer");
 // --- limite de memoria configuravel
 bool threw=false;try{loadProject(path,1000);}catch(const std::exception& e){threw=std::string(e.what()).find("memory budget")!=std::string::npos;}
 check(threw,"limite pequeno deve falhar com a mensagem de memoria");
 check(loadProject(path,N*2+10).tracks.size()==3,"o limite conta so os blocos unicos (2 blocos de N amostras)");
 fs::remove(path);
 // --- compatibilidade: projeto antigo v13 (double)
 const auto fixture=(fs::path(__FILE__).parent_path()/"fixtures"/"old_v13.ash45n").string();
 auto o=loadProject(fixture);
 check(o.tracks.size()==2&&o.tracks[0].name=="Voz antiga"&&std::abs(o.bpm-96)<1e-9,"projeto v13 abre");
 const auto& oc=o.tracks[0].clips[0];check(oc.l.size()==2000&&oc.r.size()==2000&&std::abs(oc.l[777]-.5*std::sin(777*.01))<1e-12&&std::abs(oc.r[1234]-.25*std::cos(1234*.013))<1e-12,"audio v13 exato");
 check(o.tracks[1].clips[0].l.size()==1500&&std::abs(o.tracks[1].clips[0].rate-48000)<1e-9,"clipe mono v13");
 // um projeto v13 salvo de novo vira v14 e continua igual
 saveProject(path,o);auto again=loadProject(path);check(again.tracks[0].clips[0].l.size()==2000&&std::abs(again.tracks[0].clips[0].l[777]-oc.l[777])<1e-6,"v13 -> v14");fs::remove(path);
 // --- preset de faixa (cadeia de efeitos sem clipes): vai e volta pelo mesmo formato
 {Project pp;Track t{"Vocal chain"};t.gain=-3.5f;t.pan=.25f;
  t.fx[0]=makeInsert(FX::PitchCorrection);t.fx[0].amount=100;t.fx[0].p={1,9,2,0};t.fx[0].bands[0].gain=5; // Voice = Alto
  t.fx[1]=makeInsert(FX::Compressor);t.fx[2]=makeInsert(FX::Reverb);pp.tracks.push_back(t);
  saveProject(path,pp);check(fs::file_size(path)<20000,"preset de faixa e minusculo");
  auto lp=loadProject(path,50000000ull);ensureDspBuffers(lp);check(lp.tracks.size()==1&&lp.tracks[0].clips.empty(),"preset sem clipes");
  const auto& f=lp.tracks[0].fx[0];check(f.type==FX::PitchCorrection&&std::abs(f.amount-100)<1e-6&&std::abs(f.p[0]-1)<1e-6&&std::abs(f.p[1]-9)<1e-6&&std::abs(f.p[2]-2)<1e-6&&std::abs(f.bands[0].gain-5)<1e-6,"parametros do autotune (inclusive Voice) preservados");
  check(lp.tracks[0].fx[1].type==FX::Compressor&&lp.tracks[0].fx[2].type==FX::Reverb&&std::abs(lp.tracks[0].gain+3.5f)<1e-6&&std::abs(lp.tracks[0].pan-.25f)<1e-6,"cadeia e mixer preservados");
  fs::remove(path);}
 // --- compensacao de latencia de gravacao
 {Clip c;c.rate=1000;c.start=5.0;c.l.assign(2000,.5);c.r.assign(2000,.25);shiftTakeEarlier(c,.030);
  check(std::abs(c.start-4.97)<1e-12&&c.l.size()==2000,"take recuado 30 ms");
  Clip e;e.rate=1000;e.start=.010;e.l.assign(2000,.5);e.r.assign(2000,.25);shiftTakeEarlier(e,.030);
  check(e.start==0&&e.l.size()==1980&&e.r.size()==1980,"se passar do inicio, descarta so o excedente (20 ms) nos dois canais");
  Clip m;m.rate=1000;m.start=1.0;m.l.assign(100,.1);shiftTakeEarlier(m,-.020);check(std::abs(m.start-1.020)<1e-12,"offset negativo atrasa o take");
  Clip z;z.rate=1000;z.start=2.0;z.l.assign(100,.1);shiftTakeEarlier(z,0.0);check(z.start==2.0,"zero nao altera");}
 // --- Rack (v15): canais com sample, pitch e mudo vao e voltam; passos de projetos antigos viram notas
 {Project rp;MidiPattern pat;pat.name="Kit";pat.lengthSteps=96;pat.stepsPerBeat=4; // mais de 16 passos
  for(int i=0;i<2;++i){InstrumentChannel c;c.name=i?"Snare":"Kick";c.gain=-2.5*i;c.pan=.25*i;c.pitch=i?-1:40;c.mute=i==1;c.sampleName=c.name+" 808";c.sampleRate=48000;std::vector<double> smp(5000);for(size_t k=0;k<smp.size();k++)smp[k]=.6*std::sin(double(k)*.05+i)*std::exp(-double(k)/1500.0);c.sampleL=smp;c.sampleR=i?smp:std::vector<double>{};pat.channels.push_back(c);}
  MidiNote n;n.pitch=40;n.startBeat=20.5;n.lengthBeats=.25;n.velocity=99;pat.notes.push_back(n);rp.midiPatterns.push_back(pat);
  saveProject(path,rp);auto lp=loadProject(path);const auto& q0=lp.midiPatterns[0];
  check(q0.lengthSteps==96&&q0.channels.size()==2&&q0.notes.size()==1,"padrao com mais de 16 passos preservado");
  check(q0.channels[0].pitch==40&&q0.channels[0].pitchFor(0)==40&&q0.channels[1].pitchFor(1)==38&&q0.channels[1].mute&&!q0.channels[0].mute,"pitch e mudo do canal");
  check(q0.channels[0].sampleName=="Kick 808"&&std::abs(q0.channels[0].sampleRate-48000)<1e-9&&q0.channels[0].sampleL.size()==5000&&q0.channels[0].sampleR.empty()&&q0.channels[1].sampleR.size()==5000,"sample do canal (mono/estereo) preservado");
  double e2=0;for(size_t k=0;k<5000;k++)e2=std::max(e2,std::abs(q0.channels[0].sampleL[k]-pat.channels[0].sampleL[k]));check(e2<1e-6,"audio do sample preservado");fs::remove(path);}
 {auto old=loadProject((fs::path(__FILE__).parent_path()/"fixtures"/"old_rack_v13.ash45n").string());const auto& q=old.midiPatterns[0];
  auto has=[&](int pitch,double beat){for(const auto& n:q.notes)if(n.pitch==pitch&&std::abs(n.startBeat-beat)<1e-9)return true;return false;};
  check(q.channels.size()==3&&q.notes.size()==4+2+8,"passos antigos do Rack viram notas (4 kick + 2 snare + 8 hat)");
  check(has(36,0)&&has(36,1)&&has(36,3)&&has(38,1)&&has(38,3)&&has(42,0)&&has(42,3.5),"cada passo vira uma nota no pitch do canal (kick 36, snare 38, hat 42)");
  for(const auto& n:q.notes)if(n.pitch==36){check(n.velocity==110,"velocity do passo preservada");break;}
  check(!q.channels[0].steps[0].active,"passos antigos zerados depois da migracao");}
 std::cout<<"Project format v14 tests passed\n";
}
