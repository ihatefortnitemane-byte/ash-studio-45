// Regression tests for engine safety fixes (coefficient cache, clip bounds, scheduling, lock contention).
#include "Project.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <cmath>
using namespace ash;
static std::unique_ptr<Engine> makeEngine(double start,int frames,double level){
 auto e=std::make_unique<Engine>();e->rate=48000;e->tracks.push_back(Track{"A"});
 Clip c;c.rate=48000;c.start=start;c.l.assign(size_t(frames),level);e->tracks[0].clips.push_back(c);return e;
}
int main(){
 // 0. MIDI editor snapshots release the engine lock before any GUI painting occurs.
 {Engine e;e.midiPatterns.push_back(MidiPattern{});e.midiPatterns[0].lengthSteps=32;e.midiPatterns[0].stepsPerBeat=4;e.midiPatterns[0].notes.push_back({1.0,.5,64,90});e.tempo=120;e.position=1.0;MidiPattern copy;double playhead=-1;assert(e.copyMidiPattern(0,copy,playhead));assert(copy.lengthSteps==32&&copy.notes.size()==1&&copy.notes[0].pitch==64);assert(std::abs(playhead-2.0)<1e-9);assert(e.mutex.try_lock());e.mutex.unlock();}
 // 1. Cached EQ coefficients must match a fresh computation after every parameter change.
 {Band b;b.hz=1000;b.gain=6;b.q=1;coefficients(b,48000);double first=b.b0;
  b.gain=-6;coefficients(b,48000);Band fresh;fresh.hz=1000;fresh.gain=-6;fresh.q=1;coefficients(fresh,48000);
  assert(b.b0==fresh.b0&&b.a1==fresh.a1&&b.b0!=first);
  b.gain=6;coefficients(b,48000);assert(b.b0==first);
  coefficients(b,48000,6);Band solo;solo.hz=1000;solo.gain=6;solo.q=1;coefficients(solo,48000,6);assert(b.b0==solo.b0&&b.b2==solo.b2);
  coefficients(b,44100);Band sr2;sr2.hz=1000;sr2.gain=6;sr2.q=1;coefficients(sr2,44100);assert(b.b0==sr2.b0);}
 // 2. Malformed clips must not read out of bounds (run this test under AddressSanitizer too).
 {Clip c;c.rate=48000;c.l.assign(100,.5);c.r.assign(10,.25);double l=0,r=0;Engine::sample(c,99./48000,l,r);assert(std::isfinite(l)&&std::isfinite(r));
  Clip z;z.rate=0;z.l.assign(100,1);assert(z.duration()==0);double zl=0,zr=0;Engine::sample(z,0,zl,zr);assert(zl==0&&zr==0);}
 // 3. Per-block clip skipping must not change the rendered audio.
 {auto pe=makeEngine(.5,24000,.25);Engine& e=*pe;e.toggle();std::array<float,512> l{},r{};
  double t=0;int inside=0;for(int block=0;block<100;++block){e.render(l.data(),r.data(),512);
   for(int i=0;i<512;++i,t+=1./48000){bool on=t>=.5&&t<1.;if(on)++inside;assert(std::abs(l[i]-(on?.25f:0.f))<1e-6);}}
  assert(inside>=23900&&inside<=24100);}
 // 4. Blocks that cross a clip boundary are rendered sample-accurately.
 {auto pe=makeEngine(300./48000,200,1.);Engine& e=*pe;e.toggle();std::array<float,512> l{},r{};e.render(l.data(),r.data(),512);
  for(int i=0;i<512;++i){if(i>=302&&i<498)assert(std::abs(l[i]-1.f)<1e-6);else if(i<298||i>=502)assert(l[i]==0.f);}} // +-1 frame tolerance at the edges (accumulated playhead rounding)
 // 5. A long lock held by another thread yields silence and is counted, never a crash or stale audio.
 {auto pe=makeEngine(0,48000,.5);Engine& e=*pe;e.toggle();std::array<float,256> l{},r{};
  std::atomic<bool> held{false},release{false};
  std::thread ui([&]{std::lock_guard g(e.mutex);held=true;while(!release)std::this_thread::yield();});
  while(!held)std::this_thread::yield();
  l.fill(9.f);e.render(l.data(),r.data(),256);assert(e.missedBlocks.load()==1);for(float x:l)assert(x==0.f);
  release=true;ui.join();
  e.render(l.data(),r.data(),256);assert(e.missedBlocks.load()==1&&std::abs(l[100]-.5f)<1e-6);}
 // 6. Short lock holds (typical UI edits) must usually NOT drop a block. Timing-based, so tolerant:
 //    a busy OS may deschedule the UI thread while it holds the lock.
 {auto pe=makeEngine(0,48000,.5);Engine& e=*pe;e.toggle();std::array<float,256> l{},r{};int trials=40;
  for(int k=0;k<trials;++k){auto before=e.missedBlocks.load();std::atomic<bool> held{false};
   std::thread ui([&]{std::lock_guard g(e.mutex);held=true;auto until=std::chrono::steady_clock::now()+std::chrono::microseconds(60);while(std::chrono::steady_clock::now()<until)cpuRelax();});
   while(!held)std::this_thread::yield();
   e.render(l.data(),r.data(),256);ui.join();
   if(e.missedBlocks.load()==before)assert(std::abs(l[100]-.5f)<1e-6);}
  assert(e.missedBlocks.load()<=uint64_t(trials/2));}
 std::cout<<"Coefficient cache, clip bounds, block skipping and lock contention passed\n";
}
