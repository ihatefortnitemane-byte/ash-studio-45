#include "Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
// Rack (kit de bateria): notas do padrao tocam o sample do canal com o mesmo pitch, ao vivo e gravado.
int main(){using namespace ash;
 const double sr=44100;
 auto makeEngine=[&](bool withNotes){auto e=std::make_unique<Engine>();e->rate=sr;e->tempo=120;
  MidiPattern p;p.name="Beat";p.lengthSteps=32;p.stepsPerBeat=4;
  for(int i=0;i<2;++i){InstrumentChannel c;c.name=i?"Snare":"Kick";c.sampleRate=sr;c.sampleName=c.name;std::vector<double> imp(2000,0.0);imp[0]=i?0.25:0.5;c.sampleL=imp;c.sampleR=imp;p.channels.push_back(c);}
  if(withNotes){MidiNote k;k.pitch=36;k.startBeat=0;k.lengthBeats=.25;p.notes.push_back(k);MidiNote s;s.pitch=38;s.startBeat=1;s.lengthBeats=.25;p.notes.push_back(s);MidiNote k2;k2.pitch=36;k2.startBeat=2.5;k2.lengthBeats=.25;k2.velocity=64;p.notes.push_back(k2);}
  e->midiPatterns.push_back(p);
  Track t{"Drum Rack"};Clip c;c.name="Beat";c.rate=sr;c.start=1.0;c.midiClip=true;c.midiPatternIndex=0;c.midiDuration=8;c.midiTempo=120;t.clips.push_back(c);e->tracks.push_back(std::move(t));return e;};
 auto renderSeconds=[&](Engine& e,double from,double seconds){e.seek(from);e.toggle();const int n=int(sr*seconds);std::vector<float> out(static_cast<size_t>(n)),l(256),r(256);for(int o=0;o<n;o+=256){e.render(l.data(),r.data(),256);for(int i=0;i<256&&o+i<n;i++)out[size_t(o+i)]=l[size_t(i)];}e.toggle();return out;};
 // --- notas do padrao tocam no instante certo (clipe comeca em 1.0 s; 120 bpm => 1 beat = 0.5 s)
 {auto e=makeEngine(true);auto o=renderSeconds(*e,0,4.0);
  auto at=[&](double sec){return o[size_t(std::llround(sec*sr))];};
  check(std::abs(at(1.0)-0.5f*100.f/127.f)<1e-3,"kick em beat 0 (1.0 s), velocity padrao 100");
  check(std::abs(at(1.5)-0.25f*100.f/127.f)<1e-3,"snare em beat 1 (1.5 s)");
  check(std::abs(at(2.25)-0.5f*64.f/127.f)<2e-3,"kick com velocity 64 em beat 2.5 (2.25 s)");
  check(std::abs(at(1.25))<1e-6&&std::abs(at(1.0+0.01))<1e-6,"silencio entre as batidas");
 }
 // --- mute do canal e pan
 {auto e=makeEngine(true);e->midiPatterns[0].channels[0].mute=true;auto o=renderSeconds(*e,0,2.0);check(std::abs(o[size_t(std::llround(1.0*sr))])<1e-6,"canal mudo nao toca");}
 {auto e=makeEngine(true);e->midiPatterns[0].channels[0].pan=1.0;e->seek(0);e->toggle();std::vector<float> l(256),r(256);float peakL=0,peakR=0;for(int b=0;b<260;b++){e->render(l.data(),r.data(),256);for(int i=0;i<256;i++){peakL=std::max(peakL,std::abs(l[size_t(i)]));peakR=std::max(peakR,std::abs(r[size_t(i)]));}}
  check(peakR>0.2f,"pan total a direita: canal direito toca");}
 // --- pitch personalizado do canal
 {auto e=makeEngine(true);e->midiPatterns[0].channels[1].pitch=36;e->midiPatterns[0].channels[0].pitch=60;auto o=renderSeconds(*e,0,2.0);check(std::abs(o[size_t(std::llround(1.0*sr))]-0.25f*100.f/127.f)<1e-3,"canal com pitch 36 toca onde antes era o kick");}
 // --- nota ao vivo (pad MIDI) com a faixa selecionada: toca mesmo com a transporte parada
 {auto e=makeEngine(false);e->liveTrack=0;e->liveMidi(36,127,true);std::vector<float> l(256),r(256);e->render(l.data(),r.data(),256);check(std::abs(l[0]-0.5f)<2e-3,"pad MIDI toca ao vivo com a transporte parada");
  e->liveTrack=-1;e->liveMidi(38,127,true);e->render(l.data(),r.data(),256);check(std::abs(l[0]-0.25f)<2e-3,"sem faixa MIDI: audicao do canal do padrao aberto");}
 // --- gravacao MIDI: eventos viram notas em beats relativos ao clipe
 {auto e=makeEngine(false);e->beginMidiRecord(0,0.0);e->seek(0);e->toggle();std::vector<float> l(256),r(256);
  for(int b=0;b<100;b++){ // ~0.58 s
   if(b==10)e->liveMidi(36,100,true);if(b==40)e->liveMidi(36,0,false);if(b==60)e->liveMidi(38,90,true); // 38 fica aberta ate o fim
   e->render(l.data(),r.data(),256);}
  int tr;double st;auto ev=e->endMidiRecord(tr,st);check(ev.size()==3&&tr==0,"3 eventos gravados");
  auto notes=e->recordedNotes(ev,0.0,0.6,0.0);check(notes.size()==2,"2 notas");
  check(notes[0].pitch==36&&std::abs(notes[0].startBeat-(10*256/sr)*2.0)<0.08,"inicio da 1a nota ~ bloco 10 (em beats a 120 bpm)");
  check(std::abs(notes[0].lengthBeats-(30*256/sr)*2.0)<0.12,"duracao da 1a nota ~ 30 blocos");
  check(notes[1].pitch==38&&notes[1].lengthBeats>0.05,"nota aberta e fechada no fim da gravacao");
  auto shifted=e->recordedNotes(ev,0.0,0.6,0.020);check(shifted[0].startBeat<notes[0].startBeat-0.03,"compensacao de latencia recua as notas");}
 std::cout<<"Drum rack / live MIDI / MIDI record tests passed\n";
}
