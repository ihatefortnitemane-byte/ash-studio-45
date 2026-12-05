#include "Engine.hpp"
#include "Project.hpp"
#include <filesystem>
#include <cassert>
#include <iostream>
static std::string tmpFile(const char* n){return (std::filesystem::temp_directory_path()/n).string();} // portable (Windows/Linux/macOS)
int main(){
 ash::Engine e; e.rate=44100; e.tracks.push_back(ash::Track{"Vocal"});
 std::array<float,512> in{},l{},r{};for(size_t i=0;i<in.size();++i)in[i]=i<256?.25f:-.5f;
 e.seek(3.);e.take.begin(0,3.,44100,1024);e.resetFx();e.playing=true;
 e.render(l.data(),r.data(),512,in.data());assert(e.take.count==512);assert(e.take.peaks[0]==.25f&&e.take.peaks[1]==.5f);assert(e.position>3);assert(l[0]==0&&r[0]==0);
 e.monitorTrack=0;e.tracks[0].gain=-6;e.render(l.data(),r.data(),512,in.data());assert(e.take.full());assert(std::abs(l[0]-.25f*ash::db(-6))<1e-6);assert(l[0]==r[0]);
 auto clip=e.take.finish();assert(clip.start==3&&clip.rate==44100&&clip.l.size()==1024&&clip.l[256]==-.5f&&clip.r.empty());e.stop();e.tracks[0].clips.push_back(clip);
 e.render(l.data(),r.data(),512,in.data());assert(std::abs(l[0]-.25f*ash::db(-6))<1e-6);assert(e.position==3); // monitoring while stopped, no playback
 e.monitorTrack=-1;e.render(l.data(),r.data(),512,in.data());assert(l[0]==0&&r[0]==0);
 e.toggle();e.render(l.data(),r.data(),512);assert(std::abs(l[0]-.25f*ash::db(-6))<1e-6);
 ash::Project p;p.tracks=e.tracks;ash::saveProject(tmpFile("ash_record_test.ash45n"),p);auto q=ash::loadProject(tmpFile("ash_record_test.ash45n"));assert(q.tracks[0].clips[0].l==clip.l&&q.tracks[0].clips[0].r.empty());std::filesystem::remove(tmpFile("ash_record_test.ash45n"));
 std::cout<<"Recording capture, waveform peaks, dry audio, monitoring, playback and project roundtrip passed\n";
}
