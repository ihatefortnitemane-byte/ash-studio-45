// Copy-on-write clip audio, snapshots without long engine-lock holds, and restore correctness.
#include "Project.hpp"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
#include <algorithm>
using namespace ash; using clk=std::chrono::steady_clock;
static std::unique_ptr<Engine> makeEngine(int tracks,double seconds,bool fx){
 auto e=std::make_unique<Engine>();e->rate=48000;
 for(int t=0;t<tracks;++t){Track tr{"T"+std::to_string(t)};Clip c;c.rate=48000;c.start=0;c.l.assign(size_t(48000*seconds),.05);c.r=c.l;
  tr.clips.push_back(std::move(c));if(fx){tr.fx[0]=makeInsert(FX::Echo);tr.fx[1]=makeInsert(FX::Reverb);}e->tracks.push_back(std::move(tr));}
 return e;
}
int main(){
 // 1. AudioData basics: sharing, detaching, iterator-based mutators on shared buffers
 {AudioData a;assert(a.empty()&&a.size()==0&&a.data()==nullptr);
  a.assign(1000,1.0);AudioData b=a;assert(a.shared()&&b.shared()&&a.id()==b.id());
  b.mut()[10]=5;assert(!a.shared()&&!b.shared()&&a[10]==1.0&&b[10]==5.0&&a.id()!=b.id());
  Clip c;c.l.assign(10,2.);c.r=c.l;Clip d=c;assert(d.l.id()==c.l.id());d.l.push_back(3);assert(d.l.size()==11&&c.l.size()==10);
  AudioData e;e.assign(10,0.);for(int i=0;i<10;i++)e.mut()[i]=i;AudioData f=e;
  e.erase(e.begin()+2,e.begin()+5);assert(e.size()==7&&e[2]==5&&f.size()==10&&f[2]==2);
  AudioData g=f;g.insert(g.begin()+1,3,9.0);assert(g.size()==13&&g[1]==9&&g[3]==9&&g[4]==1&&f.size()==10);
  AudioData h;h=std::vector<double>{1,2,3};const std::vector<double>& v=h;assert(v.size()==3&&v[2]==3);
  assert(f==AudioData(std::vector<double>(f.begin(),f.end()))&&!(f==g));
  AudioData k;k.insert(k.begin(),4,7.0);assert(k.size()==4&&k[3]==7);}
 // 2. The audio callback never copies shared samples (mut() asserts inside the callback) and never drops a block
 {auto e=makeEngine(2,5,true);auto snap=snapshotEngine(*e,120,4,4);
  assert(snap.tracks[0].clips[0].l.shared()&&e->tracks[0].clips[0].l.id()==snap.tracks[0].clips[0].l.id());
  e->toggle();std::vector<float> l(256),r(256);for(int i=0;i<100;++i)e->render(l.data(),r.data(),256);
  assert(e->tracks[0].clips[0].l.shared()&&e->missedBlocks.load()==0);}
 // 3. A snapshot is independent: editing the live project afterwards does not change it, and vice versa
 {auto e=makeEngine(1,2,false);auto snap=snapshotEngine(*e,120,4,4);
  e->tracks[0].clips[0].l.mut()[100]=.9;e->tracks[0].gain=-6;
  assert(snap.tracks[0].clips[0].l[100]==.05&&snap.tracks[0].gain==0&&e->tracks[0].clips[0].l[100]==.9);}
 // 4. The big DSP delay lines are put back after the snapshot, and an undo restore keeps effects working
 {auto A=makeEngine(1,2,false);Clip& c=A->tracks[0].clips[0];std::fill(c.l.mut().begin(),c.l.mut().end(),0.);c.l.mut()[0]=.5;c.r=c.l;
  A->tracks[0].fx[0]=makeInsert(FX::Echo);
  auto p=snapshotEngine(*A,120,4,4);
  assert(A->tracks[0].fx[0].dl.size()==384001&&A->tracks[0].fx[0].dr.size()==384001);   // live engine untouched
  assert(p.tracks[0].fx[0].dl.empty());                                                // snapshot carries no DSP state
  ensureDspBuffers(p);assert(p.tracks[0].fx[0].dl.size()==384001);
  auto B=std::make_unique<Engine>();B->rate=48000;B->tracks=p.tracks;B->master=p.master;
  std::vector<float> la(24000),ra(24000),lb(24000),rb(24000),tl(512),tr(512);
  A->toggle();B->toggle();for(int o=0;o<24000;o+=500){int n=std::min(500,24000-o);A->render(la.data()+o,ra.data()+o,n);B->render(lb.data()+o,rb.data()+o,n);}
  double echo=0;for(int i=11900;i<12300;++i)echo=std::max(echo,double(std::abs(la[size_t(i)])));
  assert(echo>.01);                                              // the 250 ms echo is really there...
  for(size_t i=0;i<la.size();++i)assert(la[i]==lb[i]&&ra[i]==rb[i]);}   // ...and the restored copy sounds identical
 // 5. Regression for the stutter on every edit: undo snapshots while the audio thread keeps rendering in real time
 {auto e=makeEngine(4,30,true);e->toggle();std::vector<float> l(256),r(256);for(int i=0;i<20;++i)e->render(l.data(),r.data(),256);
  const uint64_t base=e->missedBlocks.load();std::atomic<bool> stop{false};std::vector<double> holds;
  std::thread ui([&]{while(!stop){std::this_thread::sleep_for(std::chrono::milliseconds(40));auto a=clk::now();{auto p=snapshotEngine(*e,120,4,4);
    holds.push_back(std::chrono::duration<double,std::milli>(clk::now()-a).count());}}});
  const int blocks=int(1.5*48000/256);auto next=clk::now();
  for(int i=0;i<blocks;++i){e->render(l.data(),r.data(),256);next+=std::chrono::microseconds(5333);std::this_thread::sleep_until(next);}
  stop=true;ui.join();std::sort(holds.begin(),holds.end());
  assert(holds.size()>=10);
  assert(holds[holds.size()*9/10]<5.0);                                    // before: ~100 ms for this project
  assert(e->missedBlocks.load()-base<=uint64_t(blocks/20));}               // before: ~40% of the blocks were lost
 std::cout<<"Copy-on-write audio, snapshots and restore passed\n";
}
