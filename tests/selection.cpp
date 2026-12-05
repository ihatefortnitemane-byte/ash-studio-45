#include "Selection.hpp"
#include "Project.hpp"
#include <cassert>
#include <iostream>
int main(){std::vector<ash::Track> t(3);for(int i=0;i<3;i++){t[i].name="Vocal";ash::Clip c;c.start=i*2+1;c.rate=8000;c.l.resize(8000,0.2f);c.r=c.l;t[i].clips.push_back(c);t[i].gain=-i;}
auto sel=ash::selectRange(t,0,2,0,4.5);assert(sel.size()==2);auto copies=ash::copyRegions(t,sel);assert(copies.size()==2&&copies[0].clip.start==0&&copies[1].clip.start==2);auto pasted=ash::pasteRegions(t,copies,10);assert(pasted.size()==2&&t[0].clips[1].start==10&&t[1].clips[1].start==12);ash::deleteRegions(t,pasted);assert(t[0].clips.size()==1&&t[1].clips.size()==1&&t[1].gain==-1);auto one=ash::pasteRegions(t,{copies[0]},4,2);assert(one.count({2,1})&&t[2].clips[1].start==4);ash::deleteRegions(t,{{2,0},{2,1}});assert(t[2].clips.empty()&&t.size()==3);
ash::Project p;p.tracks=t;p.tracks[0].fx[0]=ash::makeInsert(ash::FX::EQ);p.tracks[0].fx[0].presetId=4;auto path=(std::filesystem::temp_directory_path()/"ash033-test.ash45n").string();ash::saveProject(path,p);auto loaded=ash::loadProject(path);assert(loaded.tracks[0].fx[0].presetId==4);std::filesystem::remove(path);std::cout<<"Selection, relative timing, region deletion, and preset roundtrip passed\n";}
