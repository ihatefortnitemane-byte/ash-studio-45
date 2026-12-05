#include "Engine.hpp"
#include "Project.hpp"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
int main(){
 using namespace ash;
 auto near=[](double a,double b){return std::abs(a-b)<1e-6;};
 // Cut Self chokes the previous voice at the next strictly later note onset; same-time notes do not choke each other.
 std::vector<MidiNote> notes{{0,4,36,100},{0,1,48,100},{2,1,36,100},{4,1,36,100}};
 assert(near(samplerNoteOffBeat(notes,0,true),2.0));
 assert(near(samplerNoteOffBeat(notes,1,true),1.0));
 assert(near(samplerNoteOffBeat(notes,2,false),3.0));
 // Attack ramp, hold plateau, decay to sustain, then release from current level.
 assert(near(samplerEnvelopeLevel(.0025,.2,5,10,20,.2,100),.5));
 assert(near(samplerEnvelopeLevel(.010,.2,5,10,20,.2,100),1.0));
 assert(near(samplerEnvelopeLevel(.025,.2,5,10,20,.2,100),.6));
 assert(near(samplerEnvelopeLevel(.080,.2,5,10,20,.2,100),.2));
 assert(near(samplerEnvelopeLevel(.200,.2,5,10,20,.2,100),.2));
 assert(near(samplerEnvelopeLevel(.250,.2,5,10,20,.2,100),.1));
 assert(near(samplerEnvelopeLevel(.300,.2,5,10,20,.2,100),0.0));
 Project p; Track t{"808"};t.samplerTrack=true;t.samplerLoaded=true;t.samplerAttackMs=12.5;t.samplerHoldMs=18;t.samplerDecayMs=240;t.samplerSustain=.35;t.samplerReleaseMs=650;t.samplerCutSelf=true;t.samplerSample.rate=44100;t.samplerSample.l.assign(32,.25);p.tracks.push_back(t);
 auto path=(std::filesystem::temp_directory_path()/"ash45-sampler-envelope-v13.ash45n").string();saveProject(path,p);auto q=loadProject(path);std::filesystem::remove(path);
 const auto& got=q.tracks.at(0);assert(near(got.samplerAttackMs,12.5));assert(near(got.samplerHoldMs,18));assert(near(got.samplerDecayMs,240));assert(near(got.samplerSustain,.35));assert(near(got.samplerReleaseMs,650));assert(got.samplerCutSelf);
 // Exercise the actual sampler render path: ADSR shapes a constant sample and a
 // zero-velocity following note still chokes the preceding voice via Cut Self.
 Engine engine;engine.rate=44100;engine.tempo=120;Track sampler{"808"};sampler.samplerTrack=true;sampler.samplerLoaded=true;sampler.samplerRoot=60;sampler.samplerGain=1;sampler.samplerAttackMs=10;sampler.samplerHoldMs=0;sampler.samplerDecayMs=0;sampler.samplerSustain=.5;sampler.samplerReleaseMs=100;sampler.samplerCutSelf=true;sampler.samplerSample.rate=44100;sampler.samplerSample.l.assign(44100,.2);sampler.samplerSample.r=sampler.samplerSample.l;Clip midi;midi.midiClip=true;midi.midiPatternIndex=0;midi.midiDuration=4;midi.midiTempo=120;midi.rate=44100;sampler.clips.push_back(midi);engine.tracks.push_back(std::move(sampler));MidiPattern pattern;pattern.lengthSteps=16;pattern.stepsPerBeat=4;pattern.notes={{0,.5,60,100},{.2,.5,60,0}};engine.midiPatterns.push_back(pattern);engine.toggle();double left[4410]{},right[4410]{};engine.render(left,right,4410);assert(std::abs(left[220]-.2*.5*(100.0/127.0))<.003);double tailL[2205]{},tailR[2205]{};engine.render(tailL,tailR,2205);assert(std::abs(tailL[2205-1]-.2*.25*(100.0/127.0))<.003);engine.stop();
 std::cout<<"Sampler ADSR render, release, Cut Self and project persistence passed\n";
}
