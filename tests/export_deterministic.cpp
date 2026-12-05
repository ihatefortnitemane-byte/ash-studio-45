// Round 7 — export determinism: dois exports do mesmo projeto saiam com o
// mesmo volume mas amostras diferentes (~20-25% de diferenca RMS, uniforme
// na musica; medido em yeeel.wav vs export novo: pico 0.7615 e RMS 0.3087
// identicos nos dois). Causa: snapshotEngine() copia por valor o estado
// pequeno dos inserts (fase dos LFOs de Chorus/Tremolo/Flanger, envelope do
// Compressor, estados de filtros) — so as delay lines grandes sao
// esvaziadas. Um LFO com fase diferente no inicio do export mantem o
// deslocamento de fase durante a musica inteira, mudando as amostras sem
// mudar o volume. O fix (exportWav chama e.resetFx() antes de renderizar)
// zera esse estado; este teste prova o mecanismo e o fix:
//  (1) sem reset, um export apos playback ao vivo difere do export limpo;
//  (2) com resetFx(), os dois exports sao bit-identicos.
#include "Engine.hpp"
#include "Project.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>
using namespace ash;
static std::vector<double> sineSample(double sr,double hz,double seconds,double amp){
 std::vector<double> v(size_t(sr*seconds));
 for(size_t i=0;i<v.size();++i) v[i]=amp*std::sin(6.28318530718*hz*double(i)/sr);
 return v;
}
static Project buildProject(){
 Project p;p.bpm=144;p.numerator=4;p.denominator=4;
 MidiPattern pat;pat.name="808";pat.lengthSteps=16;pat.stepsPerBeat=4;
 pat.notes.push_back(MidiNote{0.0,1.0,60,100,false});
 pat.notes.push_back(MidiNote{1.0,1.0,60,100,false});
 pat.notes.push_back(MidiNote{2.0,1.0,55,100,true});
 pat.notes.push_back(MidiNote{3.0,1.0,60,100,false});
 Track s808{"808"};s808.samplerTrack=true;s808.samplerLoaded=true;s808.samplerRoot=60;
 s808.samplerGain=1;s808.gain=-11.7;s808.samplerAttackMs=0;s808.samplerHoldMs=0;
 s808.samplerDecayMs=0;s808.samplerSustain=1;s808.samplerReleaseMs=50;s808.samplerCutSelf=false;
 s808.samplerSample.rate=44100;s808.samplerSample.l=sineSample(44100,55,3.0,0.8);
 s808.samplerSample.r=s808.samplerSample.l;
 s808.fx[0]=makeInsert(FX::Chorus);   // fase do LFO carregada no snapshot
 s808.fx[1]=makeInsert(FX::Compressor); // envelope carregado no snapshot
 Clip sc;sc.name="808";sc.rate=44100;sc.start=0;sc.midiClip=true;sc.midiPatternIndex=0;
 sc.midiDuration=10;sc.midiTempo=144;s808.clips.push_back(sc);
 p.tracks.push_back(std::move(s808));
 Track audio{"Audio"};audio.gain=-6.5;
 Clip ac;ac.name="Audio";ac.rate=44100;ac.start=0;
 ac.l=sineSample(44100,220,4.5,0.4);ac.r=ac.l;audio.clips.push_back(ac);
 audio.fx[0]=makeInsert(FX::Tremolo); // fase do LFO carregada no snapshot
 p.tracks.push_back(std::move(audio));
 p.midiPatterns.push_back(pat);
 p.master.gain=0;p.master.pan=0;
 ensureDspBuffers(p);
 return p;
}
// Render "export": engine novo a 44100, blocos double de 1024, como exportWav.
static std::vector<double> renderExport(const Project& p,bool reset){
 Engine e;e.tracks=p.tracks;e.master=p.master;e.midiPatterns=p.midiPatterns;
 e.rate=44100;e.tempo=p.bpm;e.numerator=p.numerator;e.denominator=p.denominator;
 if(reset)e.resetFx();
 e.seek(0);e.toggle();
 const int total=int(2.0*44100);std::vector<double> out;out.reserve(size_t(total)*2);
 std::vector<double> l(1024),r(1024);
 for(int done=0;done<total;){int chunk=std::min(1024,total-done);
  e.render(l.data(),r.data(),chunk);
  out.insert(out.end(),l.begin(),l.begin()+chunk);
  out.insert(out.end(),r.begin(),r.begin()+chunk);
  done+=chunk;}
 e.stop();return out;
}
static double maxDiff(const std::vector<double>& a,const std::vector<double>& b){
 assert(a.size()==b.size());double m=0;
 for(size_t i=0;i<a.size();++i)m=std::max(m,std::abs(a[i]-b[i]));return m;
}
int main(){
 Project p=buildProject();
 const std::vector<double> clean=renderExport(p,false);
 // Playback ao vivo de 0.37 s a 48 kHz: avanca as fases dos LFOs (Chorus
 // 0.8 Hz -> ~1.86 rad; Tremolo 4 Hz -> ~3.0 rad) e o envelope do Compressor.
 Engine live;live.tracks=p.tracks;live.master=p.master;live.midiPatterns=p.midiPatterns;
 live.rate=48000;live.tempo=p.bpm;live.numerator=p.numerator;live.denominator=p.denominator;
 live.seek(0);live.toggle();
 {std::vector<float> l(512),r(512);int total=int(0.37*48000);
  for(int done=0;done<total;){int chunk=std::min(512,total-done);
   live.render(l.data(),r.data(),chunk);done+=chunk;}}
 live.stop();
 Project dirty=snapshotEngine(live,p.bpm,p.numerator,p.denominator);
 ensureDspBuffers(dirty);
 const std::vector<double> dirtyNoReset=renderExport(dirty,false);
 const std::vector<double> dirtyReset=renderExport(dirty,true);
 const double dNoReset=maxDiff(clean,dirtyNoReset),dReset=maxDiff(clean,dirtyReset);
 std::cout<<"clean vs dirty (sem reset): max diff "<<dNoReset<<"\n";
 std::cout<<"clean vs dirty (com resetFx): max diff "<<dReset<<"\n";
 assert(dNoReset>0.01); // sem reset, o estado ao vivo muda o export (o bug)
 assert(dReset==0.0);   // com resetFx(), o export e bit-identico
 std::cout<<"Export determinism passed\n";
}
