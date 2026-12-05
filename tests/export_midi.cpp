// Regression: exporting must include MIDI (sampler / rack / instrument) notes.
// Bug: Studio::exportWav built a fresh Engine, copied tracks+master, but never
// copied midiPatterns, so Engine::render skipped every MIDI clip and only the
// audio clips were audible in the export. The fix copies midiPatterns (and
// keeps instrument state via restoreProject) and extends the export end with
// midiClipTailEnd / projectEndSeconds so note tails are not truncated.
#include "Engine.hpp"
#include "Project.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
struct MockInstrument final : ash::InstrumentRenderer {
 void prepare(double) override {}
 void reset() override {}
 std::vector<uint8_t> state() override {return {};}
 bool render(const ash::MidiPattern& p,double startBeat,double bpm,int n,float* l,float* r) override {
  (void)bpm; bool any=false;
  for(const auto& note:p.notes) if(note.startBeat<startBeat+double(n)*bpm/60.0/44100.0 && note.startBeat+note.lengthBeats>startBeat) any=true;
  if(!any) return false;
  for(int i=0;i<n;++i){l[i]=0.1f;r[i]=0.1f;}
  return true;
 }
};
static std::vector<double> sineSample(double sr,double hz,double seconds){
 std::vector<double> v(size_t(sr*seconds));
 for(size_t i=0;i<v.size();++i) v[i]=0.4*std::sin(6.28318530718*hz*double(i)/sr);
 return v;
}
int main(){
 using namespace ash;
 const double sr=44100;
 // --- Build a "live" engine: sampler track + rack track + instrument track ---
 Engine live; live.rate=sr; live.tempo=120;
 // Sampler: 2 s sine at root 60, one note at beat 0 spanning the whole clip
 // (2 beats = 1 s); the voice is gated by the note length + 50 ms release,
 // so the export must run to ~1.05 s - past the clip end, without padding
 // silence out to the full 2 s sample length.
 MidiPattern samplerPat; samplerPat.name="808"; samplerPat.lengthSteps=8; samplerPat.stepsPerBeat=4;
 samplerPat.notes.push_back(MidiNote{0.0,2.0,60,100,false});
 Track sampler{"808"}; sampler.samplerTrack=true; sampler.samplerLoaded=true; sampler.samplerRoot=60;
 sampler.samplerGain=1; sampler.samplerAttackMs=0; sampler.samplerHoldMs=0; sampler.samplerDecayMs=0;
 sampler.samplerSustain=1; sampler.samplerReleaseMs=50;
 sampler.samplerSample.rate=sr; sampler.samplerSample.l=sineSample(sr,440,2.0); sampler.samplerSample.r=sampler.samplerSample.l;
 Clip sc; sc.name="808"; sc.rate=sr; sc.start=0; sc.midiClip=true; sc.midiPatternIndex=0; sc.midiDuration=2; sc.midiTempo=120;
 sampler.clips.push_back(sc); live.tracks.push_back(std::move(sampler));
 // Rack: kick impulse at beat 0.
 MidiPattern rackPat; rackPat.name="Beat"; rackPat.lengthSteps=8; rackPat.stepsPerBeat=4;
 InstrumentChannel kick; kick.name="Kick"; kick.sampleRate=sr; std::vector<double> imp(2000,0.0); imp[0]=0.5; kick.sampleL=imp; kick.sampleR=imp;
 rackPat.channels.push_back(kick); rackPat.notes.push_back(MidiNote{0.0,0.25,36,100,false});
 Track rack{"Drum Rack"}; Clip rc; rc.name="Beat"; rc.rate=sr; rc.start=0; rc.midiClip=true; rc.midiPatternIndex=1; rc.midiDuration=2; rc.midiTempo=120;
 rack.clips.push_back(rc); live.tracks.push_back(std::move(rack));
 // Instrument track with a mock VST.
 Track inst{"Keys"}; inst.instrument=std::make_shared<MockInstrument>();
 Clip ic; ic.name="Keys"; ic.rate=sr; ic.start=0; ic.midiClip=true; ic.midiPatternIndex=2; ic.midiDuration=2; ic.midiTempo=120;
 inst.clips.push_back(ic); live.tracks.push_back(std::move(inst));
 MidiPattern instPat; instPat.name="Keys"; instPat.lengthSteps=8; instPat.stepsPerBeat=4;
 instPat.notes.push_back(MidiNote{0.0,1.0,60,100,false});
 live.midiPatterns.push_back(samplerPat); live.midiPatterns.push_back(rackPat); live.midiPatterns.push_back(instPat);

 // --- The export path (as in Studio::exportWav after the fix) ---
 auto renderExport=[&](const Engine& src,bool copyPatterns){
  Engine e; e.tracks=src.tracks; e.master=src.master; e.rate=44100; e.tempo=120;
  if(copyPatterns) e.midiPatterns=src.midiPatterns; // the fix: this line was missing
  const double end=projectEndSeconds(e.tracks,e.midiPatterns,120.0);
  e.seek(0); e.toggle();
  const int total=int(std::ceil(end*sr)); std::vector<float> out(size_t(total),0);
  std::vector<float> l(256),r(256);
  for(int o=0;o<total;o+=256){e.render(l.data(),r.data(),256);for(int i=0;i<256&&o+i<total;++i)out[size_t(o+i)]=l[size_t(i)];}
  e.toggle(); return std::pair<std::vector<float>,double>(std::move(out),end);
 };
 // Sampler tail: note ends at 1.0 s + 50 ms release -> export end must extend
 // past the 1 s clip, but not out to the 2 s sample length (voice is gated).
 {auto [out,end]=renderExport(live,true);
  check(end>1.0,"export end includes sampler release tail past the clip end");
  check(end<1.5,"export end does not pad silence out to the full sample length");
  check(std::abs(out[size_t(0.251*sr)])>0.05,"sampler note audible in export at 0.251 s");
  double tailPeak=0;for(int i=int(1.01*sr);i<int(1.04*sr);++i)tailPeak=std::max(tailPeak,std::abs(double(out[size_t(i)])));
  check(tailPeak>0.01,"sampler release tail audible past the clip end (1.01-1.04 s)");
  check(std::abs(out[0])>0.1,"rack kick impulse audible at export start");
  check(std::abs(out[size_t(0.5*sr)])>0.05,"instrument mock audible in export at 0.5 s");
 }
 // Without the copied patterns the same render is silent (the original bug).
 {auto [out,end]=renderExport(live,false);
  double peak=0; for(float v:out) peak=std::max(peak,std::abs(double(v)));
  check(peak<1e-6,"without midiPatterns the MIDI export is silent (regression guard)");
  (void)end;
 }
 std::cout<<"Export MIDI (sampler/rack/instrument + tails) passed\n";
}
