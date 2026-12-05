#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>
namespace ash {
inline bool wsolaStretch(const std::vector<double>& inL,const std::vector<double>& inR,size_t target,double sampleRate,std::vector<double>& outL,std::vector<double>& outR){
 if(inL.size()<2||target<2||!(sampleRate>0))return false;
 const auto& right=inR.size()==inL.size()?inR:inL;
 const size_t inputN=inL.size();
 if(target==inputN){outL=inL;outR=right;return true;}
 if(inputN<512||target<512){
  outL.resize(target);outR.resize(target);
  for(size_t i=0;i<target;++i){double x=double(i)*(inputN-1)/double(target-1);size_t a=size_t(x),b=std::min(a+1,inputN-1);double f=x-a;outL[i]=inL[a]+(inL[b]-inL[a])*f;outR[i]=right[a]+(right[b]-right[a])*f;}
  return true;
 }
 size_t window=std::clamp<size_t>(size_t(sampleRate*.04),512,2048);
 if(window%2)++window;
 window=std::min({window,inputN,target});
 const size_t hop=std::max<size_t>(128,window/2),overlap=window-hop;
 const size_t search=std::max<size_t>(32,size_t(sampleRate*.006));
 const double analysisHop=double(hop)*double(inputN)/double(target);
 outL.assign(target,0.0);outR.assign(target,0.0);
 size_t first=std::min(window,target);
 std::copy_n(inL.begin(),first,outL.begin());std::copy_n(right.begin(),first,outR.begin());
 for(size_t outStart=hop;outStart<target;outStart+=hop){
  const size_t frames=std::min(window,target-outStart);
  long long predicted=std::llround(double(outStart/hop)*analysisHop);
  long long maxStart=static_cast<long long>(inputN-window);
  long long lo=std::max(0LL,predicted-static_cast<long long>(search)),hi=std::min(maxStart,predicted+static_cast<long long>(search));
  double best=-1e300;size_t bestStart=size_t(std::clamp(predicted,0LL,maxStart));
  for(long long cand=lo;cand<=hi;cand+=4){
   double dot=0,aa=1e-12,bb=1e-12;
   for(size_t j=0;j<overlap;j+=8){double a=.5*(outL[outStart+j]+outR[outStart+j]),b=.5*(inL[size_t(cand)+j]+right[size_t(cand)+j]);dot+=a*b;aa+=a*a;bb+=b*b;}
   double score=dot/std::sqrt(aa*bb);
   if(score>best){best=score;bestStart=size_t(cand);}
  }
  for(size_t j=0;j<frames;j++){
   size_t dst=outStart+j,src=bestStart+j;if(src>=inputN)break;
   if(j<overlap){double a=double(j)/double(std::max<size_t>(1,overlap-1));outL[dst]=outL[dst]*(1-a)+inL[src]*a;outR[dst]=outR[dst]*(1-a)+right[src]*a;}
   else{outL[dst]=inL[src];outR[dst]=right[src];}
  }
 }
 return true;
}
}
