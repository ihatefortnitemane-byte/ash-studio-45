#include "Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
int main(){using namespace ash;Engine e;e.rate=44100;e.tracks.resize(2);Clip c;c.rate=44100;c.l.assign(44100,.1);c.r=c.l;e.tracks[0].clips.push_back(c);e.tracks[0].sends.push_back({1,0.0,0});e.tracks[1].kind=2;e.tracks[1].name="Bus 1";e.seek(0);e.toggle();float l[256]{},r[256]{};e.render(l,r,256);check(std::abs(l[100]-.2f)<1e-4,"send signal should reach bus and combine with dry output");check(std::abs(r[100]-.2f)<1e-4,"stereo send should reach bus");std::cout<<"Send render routing test passed\n";}
