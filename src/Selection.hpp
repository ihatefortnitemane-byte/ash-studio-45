#pragma once
#include "Engine.hpp"
#include <set>
#include <utility>
namespace ash {
using ClipRef=std::pair<int,int>;
using Selection=std::set<ClipRef>;
struct CopiedClip {int track; Clip clip;};
inline Selection selectRange(const std::vector<Track>& tracks,int first,int last,double left,double right){Selection out;for(int i=std::max(0,first);i<=last&&i<int(tracks.size());++i)for(int j=0;j<int(tracks[i].clips.size());++j){const auto& c=tracks[i].clips[j];if(c.start<right&&c.start+c.duration()>left)out.emplace(i,j);}return out;}
inline std::vector<CopiedClip> copyRegions(const std::vector<Track>& tracks,const Selection& selected){std::vector<CopiedClip> out;double earliest=1e100;for(auto [i,j]:selected)if(i>=0&&i<int(tracks.size())&&j>=0&&j<int(tracks[i].clips.size())){out.push_back({i,tracks[i].clips[j]});earliest=std::min(earliest,out.back().clip.start);}for(auto& c:out)c.clip.start-=earliest;return out;}
inline Selection pasteRegions(std::vector<Track>& tracks,const std::vector<CopiedClip>& copied,double start,int singleDestination=-1){Selection out;for(const auto& c:copied){int i=singleDestination>=0?singleDestination:c.track;if(i<0||i>=int(tracks.size()))continue;auto v=c.clip;v.start+=std::max(0.,start);tracks[i].clips.push_back(std::move(v));out.emplace(i,int(tracks[i].clips.size())-1);}return out;}
inline void deleteRegions(std::vector<Track>& tracks,const Selection& selected){for(auto it=selected.rbegin();it!=selected.rend();++it){auto [i,j]=*it;if(i>=0&&i<int(tracks.size())&&j>=0&&j<int(tracks[i].clips.size()))tracks[i].clips.erase(tracks[i].clips.begin()+j);}}
}
