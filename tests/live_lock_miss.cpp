// Live-vs-export loudness (Round 6): the audio callback used to wait only
// 250 us for the engine mutex before dropping a whole block as silence.
// Any UI lock hold slightly longer — e.g. sync() updating the 10 insert
// rows while holding the mutex — thinned out sustained sounds like an 808
// in live playback, while the offline export (no contention, same render)
// sounded full. The render now waits up to 1 ms (or a quarter of the block
// budget) for the lock: a 500 us UI hold must no longer lose a block.
#include "Project.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <atomic>
#include <chrono>
#include <vector>
using namespace ash;
int main(){
 auto e=std::make_unique<Engine>();e->rate=48000;Track tr{"A"};Clip c;c.rate=48000;c.start=0;c.l.assign(48000*3,.1);c.r=c.l;tr.clips.push_back(std::move(c));e->tracks.push_back(std::move(tr));
 e->toggle();std::vector<double> l(256),r(256);
 e->render(l.data(),r.data(),256);
 double peak=0;for(double v:l)peak=std::max(peak,std::abs(v));assert(peak>0.05); // sanity: the block is audible
 // UI thread holds the mutex for 500 us — longer than the old 250 us
 // window, shorter than the new 1 ms window.
 {std::atomic<bool> held{false};std::thread ui([&]{std::lock_guard g(e->mutex);held=true;const auto until=std::chrono::steady_clock::now()+std::chrono::microseconds(500);while(std::chrono::steady_clock::now()<until)std::this_thread::yield();});
  while(!held)std::this_thread::yield();
  std::fill(l.begin(),l.end(),0.0);std::fill(r.begin(),r.end(),0.0);
  const auto missedBefore=e->missedBlocks.load();
  e->render(l.data(),r.data(),256);
  ui.join();
  assert(e->missedBlocks.load()==missedBefore); // no block lost to the 500 us hold
  peak=0;for(double v:l)peak=std::max(peak,std::abs(v));assert(peak>0.05); // rendered sound, not silence
 }
 // Round 7: a 5 ms UI hold is LONGER than the 1 ms wait, so the block is
 // lost by design — but the wait must stay bounded: exactly one block is
 // counted as missed and the render returns silence promptly instead of
 // stalling until the hold ends (which would overrun the callback budget).
 {std::atomic<bool> held{false};std::thread ui([&]{std::lock_guard g(e->mutex);held=true;const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(5);while(std::chrono::steady_clock::now()<until)std::this_thread::yield();});
  while(!held)std::this_thread::yield();
  std::fill(l.begin(),l.end(),0.0);std::fill(r.begin(),r.end(),0.0);
  const auto missedBefore=e->missedBlocks.load();
  e->render(l.data(),r.data(),256);
  ui.join();
  assert(e->missedBlocks.load()==missedBefore+1); // exactly one block lost, wait expired
  peak=0;for(double v:l)peak=std::max(peak,std::abs(v));assert(peak==0.0); // silence, not stale audio
 }
 std::cout<<"Live lock-miss passed\n";
}
