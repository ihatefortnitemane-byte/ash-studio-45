#pragma once
#include "Engine.hpp"
#include <fstream>
#include <unordered_map>
#include <map>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <chrono>
#include <functional>
#include <system_error>
namespace ash {
// Native project binary v1, separate from the Python JSON format. Audio is embedded.
struct Project {std::vector<Track> tracks;Track master{"Master"};double bpm=120,anchor=0; int numerator=4,denominator=4; std::vector<MidiPattern> midiPatterns;};
namespace io {
template<class T> void put(std::ostream& o,T v){o.write(reinterpret_cast<const char*>(&v),sizeof(v));}
template<class T> T get(std::istream& i){T v{};i.read(reinterpret_cast<char*>(&v),sizeof(v));if(!i)throw std::runtime_error("Truncated project");return v;}
inline void str(std::ostream& o,const std::string& s){put(o,uint32_t(s.size()));o.write(s.data(),std::streamsize(s.size()));}
inline std::string str(std::istream& i){auto n=get<uint32_t>(i);if(n>65536)throw std::runtime_error("Invalid text");std::string s(n,' ');i.read(s.data(),n);if(!i)throw std::runtime_error("Truncated text");return s;}
inline std::vector<double> audioLegacy(std::istream& i,uint64_t& budget,int version){auto n=get<uint32_t>(i);if(n>budget)throw std::runtime_error("Project audio exceeds memory budget");budget-=n;std::vector<double> v(n);if(version>=8){i.read(reinterpret_cast<char*>(v.data()),std::streamsize(n*sizeof(double)));}else{std::vector<float> old(n);i.read(reinterpret_cast<char*>(old.data()),std::streamsize(n*sizeof(float)));std::copy(old.begin(),old.end(),v.begin());}if(!i)throw std::runtime_error("Truncated audio");return v;}
// ---- Audio v14: pool sem duplicatas + float32 (antes: double, uma copia por clipe) ------------------------------------
// Compressao opcional sem perda (a DAW instala FLAC 24 bits do JUCE; veja AudioCodec.hpp). Sem ela o audio e gravado em float32.
inline std::function<bool(const double*,size_t,std::vector<char>&)> audioEncoder;
inline std::function<bool(const char*,size_t,size_t,std::vector<double>&)> audioDecoder;
struct AudioPool{std::unordered_map<uintptr_t,uint32_t> ids;std::map<std::pair<uint64_t,uint64_t>,uint32_t> content;uint32_t next=0;std::vector<AudioData> list;};
// Hash de 64 bits do conteudo (FNV-1a sobre as palavras de 8 bytes): o mesmo arquivo importado duas vezes ocupa o espaco de uma.
inline uint64_t audioHash(const AudioData& a){uint64_t h=1469598103934665603ull;const double* d=a.data();for(size_t k=0;k<a.size();++k){uint64_t w;std::memcpy(&w,d+k,8);h=(h^w)*1099511628211ull;h^=h>>29;}return h;}
inline thread_local AudioPool* pool=nullptr;
struct PoolScope{AudioPool* previous;explicit PoolScope(AudioPool* p):previous(pool){pool=p;}~PoolScope(){pool=previous;}};
// 0 = vazio | 1 = dados novos (uint64 n + n floats) | 2 = referencia a um bloco ja gravado (uint32 indice). Retorna o indice (ou -1).
inline int64_t audio(std::ostream& o,const AudioData& a){
 if(a.empty()){put(o,uint8_t(0));return -1;}
 if(pool){auto f=pool->ids.find(a.id());if(f!=pool->ids.end()){put(o,uint8_t(2));put(o,uint32_t(f->second));return int64_t(f->second);}}
 std::pair<uint64_t,uint64_t> ck{0,0};
 if(pool){ck={uint64_t(a.size()),audioHash(a)};auto f=pool->content.find(ck);if(f!=pool->content.end()){pool->ids[a.id()]=f->second;put(o,uint8_t(2));put(o,uint32_t(f->second));return int64_t(f->second);}}
 if(audioEncoder){std::vector<char> enc;if(audioEncoder(a.data(),a.size(),enc)&&!enc.empty()&&enc.size()<a.size()*sizeof(float)){
   put(o,uint8_t(3));put(o,uint64_t(a.size()));put(o,uint64_t(enc.size()));o.write(enc.data(),std::streamsize(enc.size()));
   int64_t idx=-1;if(pool){idx=int64_t(pool->next++);pool->ids[a.id()]=uint32_t(idx);pool->content[ck]=uint32_t(idx);}return idx;}}
 put(o,uint8_t(1));put(o,uint64_t(a.size()));
 const double* d=a.data();std::vector<float> buf(65536);
 for(size_t p=0;p<a.size();){const size_t n=std::min(buf.size(),a.size()-p);for(size_t k=0;k<n;k++)buf[k]=float(d[p+k]);o.write(reinterpret_cast<const char*>(buf.data()),std::streamsize(n*sizeof(float)));p+=n;}
 int64_t idx=-1;if(pool){idx=int64_t(pool->next++);pool->ids[a.id()]=uint32_t(idx);pool->content[ck]=uint32_t(idx);}return idx;
}
// Canal direito identico ao esquerdo (mono salvo como estereo) vira uma referencia: ocupa 5 bytes em vez de uma copia.
inline void audioPair(std::ostream& o,const AudioData& l,const AudioData& r){
 const int64_t il=audio(o,l);
 if(il>=0&&!r.empty()&&r.size()==l.size()&&(r.id()==l.id()||std::equal(r.begin(),r.end(),l.begin()))){put(o,uint8_t(2));put(o,uint32_t(il));return;}
 audio(o,r);
}
inline AudioData audioV14(std::istream& i,uint64_t& budget){
 const auto tag=get<uint8_t>(i);
 if(tag==0)return AudioData{};
 if(tag==2){const auto idx=get<uint32_t>(i);if(!pool||idx>=pool->list.size())throw std::runtime_error("Invalid audio reference");return pool->list[idx];}
 if(tag==3){
  const auto n=get<uint64_t>(i);const auto bytes=get<uint64_t>(i);
  if(n>budget||n>(uint64_t(1)<<31)||bytes>(uint64_t(1)<<33))throw std::runtime_error("Project audio exceeds memory budget");
  if(!audioDecoder)throw std::runtime_error("This project uses compressed audio: open it in A$H Studio 45");
  budget-=n;std::vector<char> enc(static_cast<size_t>(bytes));i.read(enc.data(),std::streamsize(enc.size()));if(!i)throw std::runtime_error("Truncated audio");
  std::vector<double> v;if(!audioDecoder(enc.data(),enc.size(),static_cast<size_t>(n),v)||v.size()!=n)throw std::runtime_error("Could not decode project audio");
  AudioData a(std::move(v));if(pool)pool->list.push_back(a);return a;
 }
 if(tag!=1)throw std::runtime_error("Invalid audio block");
 const auto n=get<uint64_t>(i);if(n>budget||n>(uint64_t(1)<<31))throw std::runtime_error("Project audio exceeds memory budget");budget-=n;
 std::vector<double> v(static_cast<size_t>(n));std::vector<float> buf(65536);
 for(size_t p=0;p<v.size();){const size_t m=std::min(buf.size(),v.size()-p);i.read(reinterpret_cast<char*>(buf.data()),std::streamsize(m*sizeof(float)));if(!i)throw std::runtime_error("Truncated audio");for(size_t k=0;k<m;k++)v[p+k]=double(buf[k]);p+=m;}
 AudioData a(std::move(v));if(pool)pool->list.push_back(a);return a;
}
inline AudioData audioAny(std::istream& i,uint64_t& budget,int version){return version>=14?audioV14(i,budget):AudioData(audioLegacy(i,budget,version));}
inline void track(std::ostream& o,const Track& t){str(o,t.name);put(o,float(t.gain));put(o,float(t.pan));put(o,uint8_t(t.mute));put(o,uint8_t(t.solo));for(auto& f:t.fx){put(o,uint8_t(f.type));put(o,float(f.amount));put(o,uint8_t(f.bypass));put(o,int32_t(f.presetId));for(auto v:f.p)put(o,float(v));for(auto& b:f.bands){put(o,float(b.hz));put(o,float(b.gain));put(o,float(b.q));put(o,int32_t(b.type));}for(auto v:f.mbComp)put(o,float(v));for(auto v:f.mbEq)put(o,float(v)); /* v17: Ash Multiband comp amount / EQ por banda */str(o,f.externalDescription);str(o,f.externalName);put(o,uint32_t(f.externalState.size()));o.write(reinterpret_cast<const char*>(f.externalState.data()),std::streamsize(f.externalState.size()));}put(o,int32_t(t.kind));put(o,int32_t(t.output));put(o,uint32_t(t.sends.size()));for(auto a:t.sends){put(o,int32_t(a.dest));put(o,float(a.gain));put(o,int32_t(a.slot));}put(o,uint32_t(t.automation.size()));for(auto& a:t.automation){put(o,int32_t(a.target));put(o,uint32_t(a.points.size()));for(auto v:a.points){put(o,v.time);put(o,float(v.value));}}put(o,int32_t(t.busNumber));put(o,t.colour);put(o,uint32_t(t.clips.size()));for(auto& c:t.clips){str(o,c.name);put(o,c.rate);put(o,c.start);audioPair(o,c.l,c.r);put(o,uint8_t(c.midiClip));put(o,int32_t(c.midiPatternIndex));put(o,c.midiDuration);put(o,c.midiTempo);}put(o,uint8_t(t.samplerTrack));put(o,uint8_t(t.samplerLoaded));put(o,int32_t(t.midiPatternIndex));put(o,int32_t(t.samplerRoot));put(o,double(t.samplerGain));put(o,double(t.samplerAttackMs));put(o,double(t.samplerHoldMs));put(o,double(t.samplerDecayMs));put(o,double(t.samplerSustain));put(o,double(t.samplerReleaseMs));put(o,uint8_t(t.samplerCutSelf));str(o,t.samplerSample.name);put(o,t.samplerSample.rate);audioPair(o,t.samplerSample.l,t.samplerSample.r);str(o,t.instrumentDescription);str(o,t.instrumentName);put(o,uint32_t(t.instrumentState.size()));o.write(reinterpret_cast<const char*>(t.instrumentState.data()),std::streamsize(t.instrumentState.size()));}
inline float finite(float x,float lo,float hi){if(!std::isfinite(x)||x<lo||x>hi)throw std::runtime_error("Invalid parameter");return x;}
inline Track track(std::istream& i,uint64_t& budget,int version){Track t{str(i)};t.gain=finite(get<float>(i),-60,12);t.pan=finite(get<float>(i),-1,1);t.mute=get<uint8_t>(i)!=0;t.solo=get<uint8_t>(i)!=0;for(auto& f:t.fx){auto type=get<uint8_t>(i);if(type>=uint8_t(fxCount)||(version<5&&type>uint8_t(FX::DeEsser))||(version<6&&type>uint8_t(FX::TiltEQ)))throw std::runtime_error("Unknown effect");f=makeInsert(FX(type));f.amount=finite(get<float>(i),-80,20000);f.bypass=get<uint8_t>(i)!=0;f.presetId=version>=2?get<int32_t>(i):0;if(f.presetId<0||f.presetId>100)f.presetId=0;for(auto& v:f.p)v=finite(get<float>(i),-80,20000);for(auto& b:f.bands){b.hz=finite(get<float>(i),20,20000);b.gain=finite(get<float>(i),-120,24);b.q=finite(get<float>(i),0.f,40);b.type=get<int32_t>(i);if(b.type<0||b.type>6)throw std::runtime_error("Unknown EQ filter");}
if(version>=17){for(auto& v:f.mbComp)v=finite(get<float>(i),0,30); /* R19: comp por banda calibrado chega a 25.4 dB (WILL B2) — o limite 0..25 do R18 faria projetos com WILL falharem ao abrir (mesma armadilha do R14/R18) */for(auto& v:f.mbEq)v=finite(get<float>(i),-24,24);}
else if(f.type==FX::Multiband){for(int b=0;b<4;b++){const double r=f.bands[b].q;f.bands[b].q=30;f.mbComp[b]=r>1.01?12:0;f.mbEq[b]=0;}f.p[2]=0;f.p[3]=f.amount;f.amount=0;} /* <=v16: q era o ratio e amount o makeup global; mapear p/ o modelo AU: headroom 30 dB (patente), comp 12 dB quando o ratio antigo comprimia, post-gain = amount antigo */if(version>=7){f.externalDescription=str(i);f.externalName=str(i);auto bytes=get<uint32_t>(i);if(bytes>16*1024*1024||bytes>budget*4)throw std::runtime_error("Plugin state exceeds limit");budget-=(bytes+3)/4;f.externalState.resize(bytes);if(bytes&&!i.read(reinterpret_cast<char*>(f.externalState.data()),bytes))throw std::runtime_error("Truncated plugin state");}}if(version>=3){t.kind=get<int32_t>(i);t.output=get<int32_t>(i);if(t.kind<0||t.kind>2||t.output< -1||t.output>=maxTracks)throw std::runtime_error("Invalid routing");auto ns=get<uint32_t>(i);if(ns>maxTracks)throw std::runtime_error("Too many sends");int legacySlot=0;while(ns--){Send a;a.dest=get<int32_t>(i);a.gain=finite(get<float>(i),-60,12);a.slot=version>=4?get<int32_t>(i):legacySlot++;if(a.slot<0||a.slot>=maxTracks)throw std::runtime_error("Invalid send slot");if(a.dest<0||a.dest>=maxTracks)throw std::runtime_error("Invalid send");t.sends.push_back(a);}auto na=get<uint32_t>(i);if(na>294)throw std::runtime_error("Too many lanes");while(na--){Lane a;a.target=get<int32_t>(i);auto np=get<uint32_t>(i);if(a.target<0||a.target>293||np>100000)throw std::runtime_error("Invalid automation");double prev=-1;while(np--){Point v;v.time=get<double>(i);v.value=finite(get<float>(i),-120,20000);if(!std::isfinite(v.time)||v.time<0||v.time<=prev)throw std::runtime_error("Invalid automation time");prev=v.time;a.points.push_back(v);}t.automation.push_back(std::move(a));}}if(version>=4){t.busNumber=get<int32_t>(i);if(t.busNumber<0||t.busNumber>10)throw std::runtime_error("Invalid bus number");}if(version>=5)t.colour=get<uint32_t>(i);auto n=get<uint32_t>(i);if(n>10000)throw std::runtime_error("Too many clips");for(uint32_t k=0;k<n;k++){Clip c;c.name=str(i);c.rate=get<double>(i);c.start=get<double>(i);if(!std::isfinite(c.rate)||c.rate<8000||c.rate>384000||!std::isfinite(c.start)||c.start<0||c.start>86400)throw std::runtime_error("Invalid clip timing");c.l=audioAny(i,budget,version);c.r=audioAny(i,budget,version);if(version>=10){c.midiClip=get<uint8_t>(i)!=0;c.midiPatternIndex=get<int32_t>(i);c.midiDuration=get<double>(i);c.midiTempo=get<double>(i);if(c.midiClip&&(!std::isfinite(c.midiDuration)||c.midiDuration<=0||!std::isfinite(c.midiTempo)||c.midiTempo<40||c.midiTempo>240||c.midiPatternIndex<0))throw std::runtime_error("Invalid MIDI clip");}if(!c.midiClip&&(c.l.empty()||(!c.r.empty()&&c.r.size()!=c.l.size())))throw std::runtime_error("Invalid clip channels");t.clips.push_back(std::move(c));}if(version>=10){t.samplerTrack=get<uint8_t>(i)!=0;t.samplerLoaded=get<uint8_t>(i)!=0;t.midiPatternIndex=get<int32_t>(i);t.samplerRoot=get<int32_t>(i);t.samplerGain=get<double>(i);if(version>=13){t.samplerAttackMs=get<double>(i);t.samplerHoldMs=get<double>(i);t.samplerDecayMs=get<double>(i);t.samplerSustain=get<double>(i);t.samplerReleaseMs=get<double>(i);t.samplerCutSelf=get<uint8_t>(i)!=0;if(!std::isfinite(t.samplerAttackMs)||t.samplerAttackMs<0||t.samplerAttackMs>5000||!std::isfinite(t.samplerHoldMs)||t.samplerHoldMs<0||t.samplerHoldMs>5000||!std::isfinite(t.samplerDecayMs)||t.samplerDecayMs<0||t.samplerDecayMs>10000||!std::isfinite(t.samplerSustain)||t.samplerSustain<0||t.samplerSustain>1||!std::isfinite(t.samplerReleaseMs)||t.samplerReleaseMs<0||t.samplerReleaseMs>10000)throw std::runtime_error("Invalid sampler envelope");}t.samplerSample.name=str(i);t.samplerSample.rate=get<double>(i);t.samplerSample.l=audioAny(i,budget,version);t.samplerSample.r=audioAny(i,budget,version);if(t.samplerRoot<0||t.samplerRoot>127||!std::isfinite(t.samplerGain)||t.samplerGain<0||t.samplerGain>2)throw std::runtime_error("Invalid sampler settings");if(t.samplerLoaded&&(t.samplerSample.l.empty()||t.samplerSample.rate<8000||t.samplerSample.rate>384000))throw std::runtime_error("Invalid sampler sample");}if(version>=11){t.instrumentDescription=str(i);t.instrumentName=str(i);auto bytes=get<uint32_t>(i);if(bytes>16*1024*1024||bytes>budget*4)throw std::runtime_error("Instrument state exceeds limit");budget-=(bytes+3)/4;t.instrumentState.resize(bytes);if(bytes&&!i.read(reinterpret_cast<char*>(t.instrumentState.data()),bytes))throw std::runtime_error("Truncated instrument state");}return t;}
}
namespace io {
inline void midiPatterns(std::ostream& o,const std::vector<MidiPattern>& patterns){
 put(o,uint32_t(patterns.size()));
 for(const auto& p:patterns){str(o,p.name);put(o,int32_t(p.lengthSteps));put(o,int32_t(p.stepsPerBeat));put(o,uint32_t(p.channels.size()));
  for(const auto& c:p.channels){str(o,c.name);put(o,float(c.gain));put(o,float(c.pan));for(const auto& step:c.steps){put(o,uint8_t(step.active));put(o,step.velocity);}
   put(o,int32_t(c.pitch));put(o,uint8_t(c.mute));str(o,c.sampleName);put(o,c.sampleRate);audioPair(o,c.sampleL,c.sampleR);}
  put(o,uint32_t(p.notes.size()));for(const auto& n:p.notes){put(o,n.startBeat);put(o,n.lengthBeats);put(o,int32_t(n.pitch));put(o,n.velocity);put(o,uint8_t(n.slide?1:0));} /* v16: slide flag */
 }
}
inline std::vector<MidiPattern> midiPatterns(std::istream& i,int version,uint64_t& budget){std::vector<MidiPattern> out;auto count=get<uint32_t>(i);if(count>256)throw std::runtime_error("Too many MIDI patterns");while(count--){MidiPattern p;p.name=str(i);p.lengthSteps=get<int32_t>(i);p.stepsPerBeat=get<int32_t>(i);if(p.lengthSteps<1||p.lengthSteps>(version>=12?maxMidiPatternSteps:64)||p.stepsPerBeat<1||p.stepsPerBeat>16)throw std::runtime_error("Invalid MIDI pattern length");auto channels=get<uint32_t>(i);if(channels>64)throw std::runtime_error("Too many MIDI channels");while(channels--){InstrumentChannel c;c.name=str(i);c.gain=finite(get<float>(i),-60,12);c.pan=finite(get<float>(i),-1,1);for(auto& step:c.steps){step.active=get<uint8_t>(i)!=0;step.velocity=get<uint8_t>(i);}
   if(version>=15){c.pitch=std::clamp(int(get<int32_t>(i)),-1,127);c.mute=get<uint8_t>(i)!=0;c.sampleName=str(i);c.sampleRate=finite(get<double>(i),1000.0,384000.0);c.sampleL=audioAny(i,budget,version);c.sampleR=audioAny(i,budget,version);}
   p.channels.push_back(std::move(c));}auto notes=get<uint32_t>(i);if(notes>100000)throw std::runtime_error("Too many MIDI notes");while(notes--){MidiNote n;n.startBeat=get<double>(i);n.lengthBeats=get<double>(i);n.pitch=get<int32_t>(i);n.velocity=get<uint8_t>(i);n.slide=version>=16?get<uint8_t>(i)!=0:false; /* v15 and older files: slide=false */if(!std::isfinite(n.startBeat)||!std::isfinite(n.lengthBeats)||n.startBeat<0||n.lengthBeats<=0||n.startBeat>4096||n.lengthBeats>4096||n.pitch<0||n.pitch>127)throw std::runtime_error("Invalid MIDI note");p.notes.push_back(n);}if(version<15){ // projetos antigos: os passos do Rack nunca tocavam; agora viram notas (o Rack e o piano roll editam as mesmas notas)
   for(size_t q=0;q<p.channels.size();++q)for(size_t s=0;s<p.channels[q].steps.size()&&int(s)<p.lengthSteps;++s){const auto& st=p.channels[q].steps[s];if(!st.active)continue;const double start=double(s)/double(p.stepsPerBeat);const int pitch=p.channels[q].pitchFor(q);bool dup=false;for(const auto& n:p.notes)if(n.pitch==pitch&&std::abs(n.startBeat-start)<1e-6){dup=true;break;}if(dup)continue;MidiNote n;n.startBeat=start;n.lengthBeats=1.0/double(p.stepsPerBeat);n.pitch=pitch;n.velocity=st.velocity?st.velocity:100;p.notes.push_back(n);}
   for(auto& c:p.channels)for(auto& st:c.steps)st=StepCell{};
  }
  std::stable_sort(p.notes.begin(),p.notes.end(),[](const auto& a,const auto& b){return a.startBeat<b.startBeat;});out.push_back(std::move(p));}return out;
}
}
// Compensa a latencia de gravacao: coloca o take "seconds" mais cedo (negativo = mais tarde). Se passar do inicio do
// projeto, descarta o trecho inicial em vez de gerar posicao negativa.
inline void shiftTakeEarlier(Clip& c,double seconds){
 if(c.rate<=0||std::abs(seconds)<1e-9)return;
 const double newStart=c.start-seconds;
 if(newStart>=0){c.start=newStart;return;}
 const size_t trim=std::min(size_t(std::llround(-newStart*c.rate)),c.l.size());
 if(trim>0&&trim<c.l.size()){c.l.erase(c.l.begin(),c.l.begin()+std::ptrdiff_t(trim));if(!c.r.empty()&&trim<c.r.size())c.r.erase(c.r.begin(),c.r.begin()+std::ptrdiff_t(trim));}
 c.start=0;
}
// Caminhos chegam em UTF-8 (JUCE): no Windows std::string seria lido como ANSI e estragaria acentos (ex.: "Gravacao de voz").
// No macOS o std::filesystem so existe a partir do 10.15 e o deployment target e 10.13: fora do Windows o caminho segue
// como std::string (UTF-8 nativo no macOS/Linux) e o rename/copia usa <cstdio>. No Windows mantem-se std::filesystem.
#ifdef _WIN32
inline std::filesystem::path fsPath(const std::string& s){return std::filesystem::path(std::u8string(s.begin(),s.end()));}
#else
inline const std::string& fsPath(const std::string& s){return s;}
#endif
// Troca o arquivo temporario pelo definitivo. Antivirus/OneDrive costumam segurar um arquivo grande recem-gravado por alguns
// segundos e o rename falha: tenta de novo por ~5 s e, se ainda falhar, copia por cima e apaga o temporario.
#ifdef _WIN32
inline void replaceFile(const std::filesystem::path& tmp,const std::filesystem::path& dst){
 std::error_code ec;
 for(int attempt=0;attempt<25;++attempt){std::filesystem::rename(tmp,dst,ec);if(!ec)return;std::this_thread::sleep_for(std::chrono::milliseconds(200));}
 std::filesystem::copy_file(tmp,dst,std::filesystem::copy_options::overwrite_existing,ec);
 if(!ec){std::error_code ignore;std::filesystem::remove(tmp,ignore);return;}
 throw std::runtime_error("Could not finish saving ("+ec.message()+"). The complete project was kept as: "+tmp.string());
}
#else
inline void replaceFile(const std::string& tmp,const std::string& dst){
 for(int attempt=0;attempt<25;++attempt){if(std::rename(tmp.c_str(),dst.c_str())==0)return;std::this_thread::sleep_for(std::chrono::milliseconds(200));}
 {std::ifstream in(tmp,std::ios::binary);std::ofstream out(dst,std::ios::binary|std::ios::trunc);
  if(in&&out){out<<in.rdbuf();out.flush();}
  if(!in||!out)throw std::runtime_error("Could not finish saving. The complete project was kept as: "+tmp);}
 std::remove(tmp.c_str());
}
#endif
inline void saveProject(const std::string& path,const Project& p){auto tmp=path+".tmp";{std::ofstream o(fsPath(tmp),std::ios::binary|std::ios::trunc);o.write("ASH45N17",8); /* v17: Multiband comp amount / EQ por banda */io::AudioPool audioPool;io::PoolScope poolScope(&audioPool);io::put(o,p.bpm);io::put(o,p.anchor);io::put(o,int32_t(p.numerator));io::put(o,int32_t(p.denominator));io::put(o,uint32_t(p.tracks.size()));for(auto& t:p.tracks)io::track(o,t);io::track(o,p.master);io::midiPatterns(o,p.midiPatterns);o.flush();if(!o)throw std::runtime_error("Unable to save project");}replaceFile(fsPath(tmp),fsPath(path));}
inline void ensureDspBuffers(Insert& f){
 if(f.type==FX::EQ&&f.spectrum.empty())f.spectrum.assign(1024,0.0);
 if(f.dl.empty()||f.dr.empty()||(f.type==FX::PitchCorrection&&f.aux.empty())){
  auto fresh=makeInsert(f.type);
  if(f.dl.empty())f.dl=std::move(fresh.dl);
  if(f.dr.empty())f.dr=std::move(fresh.dr);
  if(f.type==FX::PitchCorrection&&f.aux.empty())f.aux.resize(4352);
 }
 if(f.type==FX::PitchCorrection&&!f.tune.dsp)prepareTune(f,44100.0);
}
inline void ensureDspBuffers(Project& p){for(auto& t:p.tracks)for(auto& f:t.fx)ensureDspBuffers(f);for(auto& f:p.master.fx)ensureDspBuffers(f);}
// Consistent copy of the editable project state for undo/save/export. The engine lock is held only for a few
// microseconds: clip audio is shared (copy-on-write) and the big DSP delay lines are swapped out around the copy.
// The returned Inserts have EMPTY delay lines: call ensureDspBuffers() before using them for audio.
inline Project snapshotEngine(Engine& e,double bpm,int numerator,int denominator){
 struct Held{Insert* f;std::vector<double> dl,dr;std::vector<float> aux;};
 std::vector<Held> held;held.reserve(size_t(slots)*(e.tracks.size()+1));
 Project p;
 {
  std::lock_guard lock(e.mutex);
  struct Restore{std::vector<Held>& h;~Restore(){for(auto& x:h){x.f->dl.swap(x.dl);x.f->dr.swap(x.dr);x.f->aux.swap(x.aux);}}} restore{held};
  auto detach=[&](Track& t){for(auto& f:t.fx)if(!f.dl.empty()||!f.dr.empty()||!f.aux.empty()){held.push_back(Held{&f,{},{},{}});held.back().dl.swap(f.dl);held.back().dr.swap(f.dr);held.back().aux.swap(f.aux);}};
  for(auto& t:e.tracks)detach(t);detach(e.master);
  p=Project{e.tracks,e.master,bpm,e.anchor.load(),numerator,denominator,e.midiPatterns};
 }
 return p;
}
// budgetSamples = limite de amostras de audio (double, 8 bytes cada na memoria) que o projeto pode carregar.
inline Project loadProject(const std::string& path,uint64_t budgetSamples=400000000ull){std::ifstream i(fsPath(path),std::ios::binary);char magic[8]{};i.read(magic,8);int version=std::string(magic,8)=="ASH45N17"?17:std::string(magic,8)=="ASH45N16"?16:std::string(magic,8)=="ASH45N15"?15:std::string(magic,8)=="ASH45N14"?14:std::string(magic,8)=="ASH45N13"?13:std::string(magic,8)=="ASH45N12"?12:std::string(magic,8)=="ASH45N11"?11:std::string(magic,8)=="ASH45N10"?10:std::string(magic,8)=="ASH45N09"?9:std::string(magic,8)=="ASH45N08"?8:std::string(magic,8)=="ASH45N07"?7:std::string(magic,8)=="ASH45N06"?6:std::string(magic,8)=="ASH45N05"?5:std::string(magic,8)=="ASH45N04"?4:std::string(magic,8)=="ASH45N03"?3:std::string(magic,8)=="ASH45N02"?2:std::string(magic,8)=="ASH45N01"?1:0;if(!i||!version)throw std::runtime_error("Not a native ASH45 project");Project p;p.bpm=io::get<double>(i);p.anchor=io::get<double>(i);if(version>=5){p.numerator=io::get<int32_t>(i);p.denominator=io::get<int32_t>(i);if(p.numerator<1||p.numerator>12||(p.denominator!=4&&p.denominator!=8))throw std::runtime_error("Invalid meter");}if(!std::isfinite(p.bpm)||p.bpm<40||p.bpm>240||!std::isfinite(p.anchor)||p.anchor<0||p.anchor>86400)throw std::runtime_error("Invalid tempo or position");auto n=io::get<uint32_t>(i);if(n>maxTracks)throw std::runtime_error("Too many tracks");uint64_t budget=budgetSamples;io::AudioPool audioPool;io::PoolScope poolScope(&audioPool);for(uint32_t k=0;k<n;k++)p.tracks.push_back(io::track(i,budget,version));p.master=io::track(i,budget,version);if(version>=9)p.midiPatterns=io::midiPatterns(i,version,budget);std::array<int,maxTracks> order{};for(auto& t:p.tracks){if(t.output>=int(n))throw std::runtime_error("Invalid output");for(auto a:t.sends)if(a.dest>=int(n))throw std::runtime_error("Invalid send");}if(!routingOrder(p.tracks,order))throw std::runtime_error("Routing cycle");return p;}
inline bool splitClip(Track& t,size_t index,double time){if(index>=t.clips.size())return false;auto& c=t.clips[index];double offset=(time-c.start)*c.rate;if(offset<1||offset>=double(c.l.size()-1))return false;size_t k=size_t(std::round(offset));if(k==0||k>=c.l.size())return false;Clip right;right.name=c.name;right.rate=c.rate;right.start=c.start+k/c.rate;right.l.assign(c.l.begin()+k,c.l.end());c.l.resize(k);if(!c.r.empty()){right.r.assign(c.r.begin()+k,c.r.end());c.r.resize(k);}t.clips.insert(t.clips.begin()+index+1,std::move(right));return true;}
}
