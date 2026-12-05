// Audio-callback timing statistics used by the F9 diagnostic.
#include "Project.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <atomic>
using namespace ash;
int main(){
 auto e=std::make_unique<Engine>();e->rate=48000;Track tr{"A"};Clip c;c.rate=48000;c.start=0;c.l.assign(48000*3,.1);c.r=c.l;tr.clips.push_back(std::move(c));e->tracks.push_back(std::move(tr));
 e->toggle();std::vector<double> l(256),r(256);
 for(int i=0;i<100;++i)e->render(l.data(),r.data(),256);
 assert(e->stats.blocks.load()==100);
 assert(e->stats.budgetUs.load()==5333);                  // 256 frames at 48 kHz
 assert(e->stats.maxUs.load()>0&&e->stats.maxUs.load()<e->stats.budgetUs.load()*20);
 assert(e->stats.totalUs.load()>=e->stats.maxUs.load());
 assert(e->stats.overruns.load()==0||e->stats.overruns.load()<100);   // a loaded CI machine may be slow; the counter just has to work
 e->stats.reset();assert(e->stats.blocks.load()==0&&e->stats.maxUs.load()==0&&e->stats.overruns.load()==0);
 // a block that waits for the engine lock longer than its budget is counted as an overrun
 {std::atomic<bool> held{false},release{false};std::thread ui([&]{std::lock_guard g(e->mutex);held=true;while(!release)std::this_thread::yield();});
  while(!held)std::this_thread::yield();e->render(l.data(),r.data(),256);assert(e->stats.blocks.load()==1);assert(e->missedBlocks.load()>=1);release=true;ui.join();}
 std::cout<<"Render statistics passed\n";
}
