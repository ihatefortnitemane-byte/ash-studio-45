// Round 7 — live-vs-export loudness audit: the F9 log showed only 6 lost
// blocks in 123,654 (0.005%), so the mutex-loss mechanism cannot explain
// the 808 hitting much harder in the exported WAV. This test proves the two
// render paths are identical in LEVEL: the same project rendered through
// the live path (float overload, 48 kHz, 512-sample device blocks) and
// through the export path (double render, 44.1 kHz, 1024-sample blocks, as
// exportWav does) must agree on peak and RMS within 2%. The project
// exercises the level-sensitive stages: a sampler 808 (incl. a slide note),
// an audio clip (resampled 44.1k -> 48k live), a rack kick, a Compressor
// (sr-dependent attack/release envelope) on the 808, track gains/pans and
// the master gain. If a future change introduces a gain difference between
// the paths, this test catches it.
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
 // 808 sampler track, -11.7 dB (como a faixa do usuario), Compressor on.
 MidiPattern pat;pat.name="808";pat.lengthSteps=16;pat.stepsPerBeat=4;
 pat.notes.push_back(MidiNote{0.0,1.0,60,100,false});
 pat.notes.push_back(MidiNote{1.0,1.0,60,100,false});
 pat.notes.push_back(MidiNote{2.0,1.0,55,100,true}); // slide 60 -> 55
 pat.notes.push_back(MidiNote{3.0,1.0,60,100,false});
 Track s808{"808"};s808.samplerTrack=true;s808.samplerLoaded=true;s808.samplerRoot=60;
 s808.samplerGain=1;s808.gain=-11.7;s808.samplerAttackMs=0;s808.samplerHoldMs=0;
 s808.samplerDecayMs=0;s808.samplerSustain=1;s808.samplerReleaseMs=50;s808.samplerCutSelf=false;
 s808.samplerSample.rate=44100;s808.samplerSample.l=sineSample(44100,55,3.0,0.8);
 s808.samplerSample.r=s808.samplerSample.l;
 s808.fx[0]=makeInsert(FX::Compressor);
 Clip sc;sc.name="808";sc.rate=44100;sc.start=0;sc.midiClip=true;sc.midiPatternIndex=0;
 sc.midiDuration=10;sc.midiTempo=144;s808.clips.push_back(sc);
 p.tracks.push_back(std::move(s808));
 // Audio clip track, -6.5 dB.
 Track audio{"Audio"};audio.gain=-6.5;
 Clip ac;ac.name="Audio";ac.rate=44100;ac.start=0;
 ac.l=sineSample(44100,220,4.5,0.4);ac.r=ac.l;audio.clips.push_back(ac);
 p.tracks.push_back(std::move(audio));
 // Rack kick, beats 0 e 2 (pitch 36 = pads[0]).
 MidiPattern rackPat;rackPat.name="Beat";rackPat.lengthSteps=16;rackPat.stepsPerBeat=4;
 InstrumentChannel kick;kick.name="Kick";kick.sampleRate=44100;
 std::vector<double> imp(2000,0.0);imp[0]=0.5;kick.sampleL=imp;kick.sampleR=imp;
 rackPat.channels.push_back(kick);
 rackPat.notes.push_back(MidiNote{0.0,0.25,36,100,false});
 rackPat.notes.push_back(MidiNote{2.0,0.25,36,100,false});
 Track rack{"Drum Rack"};Clip rc;rc.name="Beat";rc.rate=44100;rc.start=0;rc.midiClip=true;
 rc.midiPatternIndex=1;rc.midiDuration=10;rc.midiTempo=144;rack.clips.push_back(rc);
 p.tracks.push_back(std::move(rack));
 p.midiPatterns.push_back(pat);p.midiPatterns.push_back(rackPat);
 p.master.gain=0;p.master.pan=0;
 return p;
}
struct Level{double peak=0,rms=0;};
static Level renderLive(const Project& p,double seconds){
 Engine e;e.tracks=p.tracks;e.master=p.master;e.midiPatterns=p.midiPatterns;
 e.rate=48000;e.tempo=p.bpm;e.numerator=p.numerator;e.denominator=p.denominator;
 e.seek(0);e.toggle();
 const int total=int(seconds*48000);std::vector<float> l(512),r(512);
 Level out;double sumSq=0;long n=0;
 for(int done=0;done<total;){int chunk=std::min(512,total-done);
  e.render(l.data(),r.data(),chunk);
  for(int i=0;i<chunk;++i){double a=std::abs(double(l[i])),b=std::abs(double(r[i]));
   out.peak=std::max({out.peak,a,b});sumSq+=double(l[i])*l[i]+double(r[i])*r[i];n+=2;}
  done+=chunk;}
 out.rms=std::sqrt(sumSq/std::max(1L,n));e.stop();return out;
}
static Level renderExport(const Project& p,double seconds){
 // Mesmo caminho do exportWav: engine novo, copia das faixas/master/padroes,
 // 44100 Hz, blocos double de 1024, sem normalizacao.
 Engine e;e.tracks=p.tracks;e.master=p.master;e.midiPatterns=p.midiPatterns;
 e.rate=44100;e.tempo=p.bpm;e.numerator=p.numerator;e.denominator=p.denominator;
 e.seek(0);e.toggle();
 const int total=int(seconds*44100);std::vector<double> l(1024),r(1024);
 Level out;double sumSq=0;long n=0;
 for(int done=0;done<total;){int chunk=std::min(1024,total-done);
  e.render(l.data(),r.data(),chunk);
  for(int i=0;i<chunk;++i){double a=std::abs(l[i]),b=std::abs(r[i]);
   out.peak=std::max({out.peak,a,b});sumSq+=l[i]*l[i]+r[i]*r[i];n+=2;}
  done+=chunk;}
 out.rms=std::sqrt(sumSq/std::max(1L,n));e.stop();return out;
}
int main(){
 Project p=buildProject();
 const Level live=renderLive(p,4.0), exp=renderExport(p,4.0);
 std::cout<<"live  peak "<<live.peak<<" rms "<<live.rms<<"\n";
 std::cout<<"export peak "<<exp.peak<<" rms "<<exp.rms<<"\n";
 assert(live.peak>0.05&&exp.peak>0.05); // sinal audivel nos dois caminhos
 assert(live.rms>0.01&&exp.rms>0.01);
 const double peakDiff=std::abs(live.peak-exp.peak)/exp.peak;
 const double rmsDiff=std::abs(live.rms-exp.rms)/exp.rms;
 std::cout<<"peak diff "<<peakDiff*100<<"% rms diff "<<rmsDiff*100<<"%\n";
 assert(peakDiff<0.02); // live e export devem ter o mesmo nivel (tolerancia 2%)
 assert(rmsDiff<0.02);
 std::cout<<"Live/export level equivalence passed\n";
}
