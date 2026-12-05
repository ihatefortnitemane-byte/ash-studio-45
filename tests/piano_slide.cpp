// Piano Roll slide notes (FL Studio style) for 808s: a slide note glides the
// sounding voice's pitch instead of retriggering, and the flag survives
// save/load (project format v16; v15 and older load with slide=false).
#include "Engine.hpp"
#include "Project.hpp"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <vector>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
// Dominant frequency in [t0,t1) via zero crossings.
static double freqIn(const std::vector<float>& out,double sr,double t0,double t1){
 int crossings=0; const size_t a=size_t(t0*sr),b=size_t(t1*sr);
 for(size_t i=a+1;i<b&&i<out.size();++i) if((out[i-1]<0)!=(out[i]<0)) ++crossings;
 return crossings*0.5/(t1-t0);
}
static std::vector<float> renderSampler(bool slide,double seconds=1.2){
 using namespace ash;
 const double sr=44100;
 Engine e; e.rate=sr; e.tempo=120;
 Track t{"808"}; t.samplerTrack=true; t.samplerLoaded=true; t.samplerRoot=69;
 t.samplerGain=1; t.samplerAttackMs=0; t.samplerHoldMs=0; t.samplerDecayMs=0;
 t.samplerSustain=1; t.samplerReleaseMs=50;
 t.samplerSample.rate=sr; t.samplerSample.l.assign(size_t(2*sr),0.0);
 for(size_t i=0;i<t.samplerSample.l.size();++i) t.samplerSample.l.mut()[i]=0.4*std::sin(6.28318530718*440.0*double(i)/sr);
 t.samplerSample.r=t.samplerSample.l;
 Clip c; c.name="808"; c.rate=sr; c.start=0; c.midiClip=true; c.midiPatternIndex=0; c.midiDuration=4; c.midiTempo=120;
 t.clips.push_back(c); e.tracks.push_back(std::move(t));
 MidiPattern p; p.lengthSteps=16; p.stepsPerBeat=4;
 p.notes.push_back(MidiNote{0.0,1.0,69,100,false});       // A4 (440 Hz)
 p.notes.push_back(MidiNote{1.0,1.0,81,100,slide});      // A5 (880 Hz), slide or plain
 e.midiPatterns.push_back(p);
 e.seek(0); e.toggle();
 std::vector<float> l(256),r(256),out(size_t(seconds*sr),0);
 for(int o=0;o<int(seconds*sr);o+=256){e.render(l.data(),r.data(),256);for(int i=0;i<256&&o+i<int(seconds*sr);++i)out[size_t(o+i)]=l[size_t(i)];}
 e.toggle(); return out;
}
int main(){
 using namespace ash;
 const double sr=44100;
 // Glide helpers are exact for a plain -> plain glide.
 check(std::abs(glideAdvance(1.0,1.0,0.5,0.25,sr)-0.25*sr)<1.0,"glideAdvance constant ratio");
 {double adv=glideAdvance(1.0,2.0,0.5,0.25,sr);
  double expected=0.5*(std::pow(2.0,0.5)-1.0)/std::log(2.0)*sr;
  check(std::abs(adv-expected)<2.0,"glideAdvance exponential integral");}
 check(std::abs(glideRatioAt(1.0,2.0,0.5,0.0)-1.0)<1e-9,"glide starts at the old ratio");
 check(std::abs(glideRatioAt(1.0,2.0,0.5,0.5)-2.0)<1e-9,"glide ends at the target ratio");
 check(std::abs(glideRatioAt(1.0,2.0,0.5,0.25)-std::sqrt(2.0))<1e-9,"glide is linear in semitones (midpoint = +6 st)");
 // At 120 bpm a beat is 0.5 s: slide starts at 0.5 s, ends at 1.0 s.
 {auto out=renderSampler(true);
  double fEarly=freqIn(out,sr,0.55,0.65); // just after the slide starts
  double fLate=freqIn(out,sr,0.90,1.00);  // near the end of the slide
  std::cout<<"slide: early "<<fEarly<<" Hz, late "<<fLate<<" Hz\n";
  check(fEarly>400&&fEarly<650,"slide starts near the old pitch, not at the target");
  check(fLate>750,"slide approaches the target pitch by the end");
  check(std::abs(out[size_t(0.51*sr)])>0.01,"slide voice keeps sounding through the glide");
 }
 {auto out=renderSampler(false); // same notes, no slide: retrigger at 880 Hz
  double fEarly=freqIn(out,sr,0.55,0.65);
  std::cout<<"plain: early "<<fEarly<<" Hz\n";
  check(fEarly>800,"plain note jumps straight to the target pitch");
 }
 // Slide flag round-trips through the v16 project format.
 {
  Project p; MidiPattern pat; pat.name="808"; pat.lengthSteps=16; pat.stepsPerBeat=4;
  pat.notes.push_back(MidiNote{0.0,1.0,69,100,false});
  pat.notes.push_back(MidiNote{1.0,1.0,81,100,true});
  p.midiPatterns.push_back(pat);
  auto path=(std::filesystem::temp_directory_path()/"ash45-slide-v16.ash45n").string();
  saveProject(path,p); auto q=loadProject(path); std::filesystem::remove(path);
  check(q.midiPatterns.size()==1&&q.midiPatterns[0].notes.size()==2,"v16 round-trip keeps notes");
  check(!q.midiPatterns[0].notes[0].slide&&q.midiPatterns[0].notes[1].slide,"slide flag survives save/load");
 }
 // Old project files load with slide=false.
 {
  auto q=loadProject((std::filesystem::path(__FILE__).parent_path()/"fixtures"/"old_v13.ash45n").string());
  for(const auto& pat:q.midiPatterns) for(const auto& n:pat.notes) check(!n.slide,"v13 project loads with slide=false");
 }
 std::cout<<"Piano Roll slide (glide + v16 persistence) passed\n";
}
