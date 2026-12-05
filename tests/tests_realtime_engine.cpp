#include "src/RealtimeEngine.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace ash::rt;
int main() {
    SpscQueue<int, 4> q; int x=0;
    assert(q.empty()); assert(q.push(1)); assert(q.push(2));
    assert(q.pop(x) && x==1); assert(q.pop(x) && x==2); assert(q.empty());
    RealtimeEngine e; e.prepare(48000.0);
    float inL[256], inR[256], outL[256], outR[256];
    for(int i=0;i<256;++i) inL[i]=inR[i]=0.25f;
    TrackBuffer input[1]{{inL,inR}};
    e.process(input,1,outL,outR,256);
    assert(std::isfinite(outL[255]) && outL[255] > 0.0f);
    e.setGainDb(0,-6.0); e.process(input,1,outL,outR,256);
    assert(outL[255] < 0.25f && outL[255] > 0.05f); // smoothed, not stepped
    e.setMute(0,true); e.process(input,1,outL,outR,256);
    assert(std::abs(outL[255]) < 0.15f);
    e.setMute(0,false); e.setSolo(0,true); e.process(input,1,outL,outR,256);
    assert(outL[255] > 0.0f);
    e.setPan(0,1.0); e.process(input,1,outL,outR,256);
    assert(outL[255] < outR[255]);
    e.setMasterDb(-120.0);
    for (int block=0; block<8; ++block) e.process(input,1,outL,outR,256);
    assert(std::abs(outR[255]) < 0.02f);
    std::cout << "realtime engine tests passed\n";
}
