#include "Project.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
int main(){
 ash::Project p; ash::MidiPattern pattern; pattern.name="Groove A"; pattern.lengthSteps=256; pattern.stepsPerBeat=4;
 ash::InstrumentChannel kick; kick.name="Kick"; kick.steps[0]={true,120}; kick.steps[8]={true,100};
 ash::InstrumentChannel hat; hat.name="Closed Hat"; hat.steps[2]={true,80};
 pattern.channels.push_back(kick); pattern.channels.push_back(hat); pattern.notes.push_back({200.5,0.75,64,110}); p.midiPatterns.push_back(pattern);
 ash::MidiPattern longPattern; longPattern.name="Long arrangement"; longPattern.lengthSteps=ash::maxMidiPatternSteps; longPattern.stepsPerBeat=8; longPattern.notes.push_back({2047.5,0.5,72,96}); p.midiPatterns.push_back(longPattern);
 const auto path=(std::filesystem::temp_directory_path()/"ash_midi_roundtrip.ash45n").string(); ash::saveProject(path,p); auto loaded=ash::loadProject(path);
 assert(loaded.midiPatterns.size()==2); const auto& q=loaded.midiPatterns.front(); assert(q.name=="Groove A"&&q.lengthSteps==256&&q.channels.size()==2);
 assert(q.channels[0].steps[0].active&&q.channels[0].steps[0].velocity==120); assert(q.channels[1].steps[2].active); assert(q.notes.size()==1&&q.notes[0].pitch==64&&q.notes[0].startBeat==200.5&&q.notes[0].lengthBeats==0.75);
 const auto& longLoaded=loaded.midiPatterns[1]; assert(longLoaded.lengthSteps==ash::maxMidiPatternSteps&&longLoaded.notes.size()==1&&longLoaded.notes[0].startBeat==2047.5);
 std::filesystem::remove(path); std::cout<<"MIDI pattern serialization roundtrip passed (16 bars and 512-bar pattern preserved)\n";
}
