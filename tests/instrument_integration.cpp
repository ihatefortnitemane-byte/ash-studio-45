#include "Engine.hpp"
#include "Project.hpp"
#include <cassert>
#include <filesystem>
#include <cmath>

struct TestInstrument final : ash::InstrumentRenderer {
 int prepareCalls=0, resetCalls=0, renderCalls=0;
 void prepare(double) override { ++prepareCalls; }
 void reset() override { ++resetCalls; }
 std::vector<uint8_t> state() override { return {1,2,3,4}; }
 bool render(const ash::MidiPattern& p,double startBeat,double bpm,int n,float* l,float* r) override {
  ++renderCalls; std::fill_n(l,n,0.0f); std::fill_n(r,n,0.0f);
  const double end=startBeat+n*std::clamp(bpm,20.0,400.0)/(60.0*44100.0);
  for(const auto& note:p.notes) if(note.startBeat<end && note.startBeat+note.lengthBeats>startBeat)
   for(int i=0;i<n;++i){double beat=startBeat+i*std::clamp(bpm,20.0,400.0)/(60.0*44100.0);if(beat>=note.startBeat&&beat<note.startBeat+note.lengthBeats)l[i]=r[i]=0.25f;}
  return true;
 }
};
int main(){
 // Project v11 persists instrument identity and opaque plugin state.
 ash::Project p; ash::Track t{"VSTi Track"};t.instrumentDescription="<PLUGIN/>";t.instrumentName="Test Synth";t.instrumentState={9,8,7};
 ash::MidiPattern pattern;pattern.notes.push_back({0.0,1.0,60,100});p.midiPatterns.push_back(pattern);
 ash::Clip clip;clip.name="MIDI";clip.midiClip=true;clip.midiPatternIndex=0;clip.midiDuration=4;clip.midiTempo=120;t.clips.push_back(clip);p.tracks.push_back(t);
 auto path=(std::filesystem::temp_directory_path()/"ash45_instrument_persistence.ash45n").string();
 ash::saveProject(path,p);auto loaded=ash::loadProject(path);std::filesystem::remove(path);
 assert(loaded.tracks.size()==1);assert(loaded.tracks[0].instrumentDescription=="<PLUGIN/>");assert(loaded.tracks[0].instrumentName=="Test Synth");assert((loaded.tracks[0].instrumentState==std::vector<uint8_t>{9,8,7}));
 // The Engine invokes the track instrument for MIDI clips and routes its audio to master.
 ash::Engine e;e.rate=44100;e.tempo=120;e.tracks.push_back(std::move(t));e.midiPatterns=p.midiPatterns;
 auto instrument=std::make_shared<TestInstrument>();e.tracks[0].instrument=instrument;instrument->prepare(44100);e.toggle();
 std::array<double,ash::hostBlock> left{},right{};e.render(left.data(),right.data(),ash::hostBlock);
 assert(instrument->renderCalls>0);assert(std::any_of(left.begin(),left.end(),[](double x){return x>0.1;}));assert(std::any_of(right.begin(),right.end(),[](double x){return x>0.1;}));
 const int firstPassCalls=instrument->renderCalls;
 e.stop();assert(instrument->resetCalls>0);
 // Regression: a second transport pass must call the instrument again and
 // produce audio after the first pass has been stopped/reset.
 e.toggle();
 std::fill(left.begin(),left.end(),0.0);std::fill(right.begin(),right.end(),0.0);
 e.render(left.data(),right.data(),ash::hostBlock);
 assert(instrument->renderCalls>firstPassCalls);
 assert(std::any_of(left.begin(),left.end(),[](double x){return x>0.1;}));
 assert(std::any_of(right.begin(),right.end(),[](double x){return x>0.1;}));
 e.stop();
}
