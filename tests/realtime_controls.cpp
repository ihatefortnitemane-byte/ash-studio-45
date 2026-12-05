#include "Project.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
using namespace ash;

static double peak(const std::array<float,512>& x) {
 double p=0; for(float v:x)p=std::max(p,std::abs(double(v))); return p;
}
static void addToneClip(Engine& e,int track,double value) {
 Clip c; c.rate=48000; c.start=0; c.l.assign(48000,value); e.tracks[size_t(track)].clips.push_back(std::move(c));
}
int main() {
 // A UI gain change is queued without taking Engine::mutex and is applied by render.
 {
  Engine e; e.rate=48000; e.tracks.emplace_back("Gain"); addToneClip(e,0,.5); e.toggle();
  std::array<float,512> l{},r{}; e.render(l.data(),r.data(),512); const double before=peak(l);
  assert(before>.49); assert(e.setTrackGainDb(0,-60.0));
  e.render(l.data(),r.data(),512); const double during=peak(l);
  assert(during<before && during>.001); // smoothed, not an instantaneous step
  for(int i=0;i<20;++i)e.render(l.data(),r.data(),512);
  assert(peak(l)<.002);
 }
 // Mute is also queued and ramps down rather than cutting the waveform abruptly.
 {
  Engine e; e.rate=48000; e.tracks.emplace_back("Mute"); addToneClip(e,0,.4); e.toggle();
  std::array<float,512> l{},r{}; e.render(l.data(),r.data(),512); assert(peak(l)>.39);
  assert(e.setTrackMute(0,true)); e.render(l.data(),r.data(),512);
  assert(peak(l)>.01 && peak(l)<.4);
  for(int i=0;i<20;++i)e.render(l.data(),r.data(),512);
  assert(peak(l)<.002);
 }
 // Solo state is applied on the audio thread and non-solo tracks fade out.
 {
  Engine e; e.rate=48000; e.tracks.emplace_back("Solo"); e.tracks.emplace_back("Other");
  addToneClip(e,0,.2); addToneClip(e,1,.3); e.toggle();
  std::array<float,512> l{},r{}; e.render(l.data(),r.data(),512); assert(peak(l)>.49);
  assert(e.setTrackSolo(0,true)); e.render(l.data(),r.data(),512);
  assert(peak(l)>.1 && peak(l)<.5);
  for(int i=0;i<20;++i)e.render(l.data(),r.data(),512);
  assert(std::abs(peak(l)-.2)<.002);
 }
 // Send and insert-effect parameter changes are delivered through the same queue.
 {
  Engine e; e.rate=48000; e.tracks.emplace_back("FX"); e.tracks[0].fx[0]=makeInsert(FX::Compressor);
  e.tracks[0].sends.push_back({-1,-12,3});
  assert(e.setSendGain(0,3,-6.0)); assert(e.setFxAmount(0,0,-18.0));
  assert(e.setFxParam(0,0,0,5.0)); e.toggle(); std::array<float,512> l{},r{};
  e.render(l.data(),r.data(),512);
  assert(std::abs(e.tracks[0].sends[0].gain+6.0)<1e-9);
  assert(std::abs(e.tracks[0].fx[0].amount+18.0)<1e-9);
  assert(std::abs(e.tracks[0].fx[0].p[0]-5.0)<1e-9);
 }
 // The queue reports overflow instead of overwriting unread commands.
 {
  Engine e; UiCommand c{}; for(int i=0;i<4095;++i)assert(e.postUiCommand(c));
  assert(!e.postUiCommand(c)); assert(e.droppedUiCommands.load()==1);
 }
 std::cout << "Queued gain, mute, solo smoothing and queue overflow tests passed\n";
}
