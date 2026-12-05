#include "Project.hpp"
#include <filesystem>
#include <cassert>
#include <iostream>
static std::string tmpFile(const char* n){return (std::filesystem::temp_directory_path()/n).string();} // portable (Windows/Linux/macOS)
struct Mock : ash::ExternalProcessor {
 int calls=0,total=0;double gain=2,offset=0;double seenBpm=0;
 void process(double* l,double* r,int n,double,double bpm,int,int,bool) override {assert(n>0&&n<=ash::hostBlock);++calls;total+=n;seenBpm=bpm;for(int i=0;i<n;++i){l[i]=l[i]*gain+offset;r[i]=r[i]*gain+offset;}}
 std::vector<uint8_t> state() override{return {0,1,255,0,48};}
 void prepare(double) override{} void reset() override{}
};
int main(){ash::Engine e;e.tempo=95;e.tracks.push_back(ash::Track{"Lead"});e.tracks.push_back(ash::Track{"Bus"});e.tracks[1].kind=1;e.tracks[0].output=1;ash::Clip c;c.l.assign(48000,.05f);c.rate=48000;e.rate=48000;e.tracks[0].clips.push_back(c);auto insert=[](std::shared_ptr<Mock> m){ash::Insert f;f.externalDescription="<PLUGIN name='Mock'/>";f.externalName="Mock";f.external=m;return f;};auto a=std::make_shared<Mock>(),b=std::make_shared<Mock>(),m=std::make_shared<Mock>();b->gain=1;b->offset=.1f;m->gain=.5f;e.tracks[0].fx[0]=insert(a);e.tracks[0].fx[1]=ash::makeInsert(ash::FX::StereoWidth);e.tracks[0].fx[2]=insert(b);e.master.fx[0]=insert(m);std::array<float,1200> l{},r{};e.toggle();e.render(l.data(),r.data(),1200);assert(a->calls==3&&a->total==1200&&a->seenBpm==95);assert(std::abs(l[10]-.1f)<1e-6&&l==r);e.tracks[0].fx[0].bypass=true;e.render(l.data(),r.data(),1200);assert(a->total==1200&&std::abs(l[10]-.075f)<1e-6);e.tracks[0].fx[0].bypass=false;e.tracks[0].fx[0].external.reset();e.render(l.data(),r.data(),1200);assert(std::abs(l[10]-.075f)<1e-6);ash::Project p;p.tracks=e.tracks;p.master=e.master;p.tracks[0].fx[0].externalState=a->state();ash::saveProject(tmpFile("ash_host_test.ash45n"),p);auto q=ash::loadProject(tmpFile("ash_host_test.ash45n"));auto& f=q.tracks[0].fx[0];assert(f.occupied()&&!f.external&&f.externalName=="Mock"&&f.externalDescription==p.tracks[0].fx[0].externalDescription&&f.externalState==a->state());std::filesystem::remove(tmpFile("ash_host_test.ash45n"));std::cout<<"External block ordering, master/bus routing, bypass, missing effects, and state persistence passed\n";}
