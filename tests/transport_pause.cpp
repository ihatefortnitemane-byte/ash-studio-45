#include "Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
int main(){using namespace ash;Engine e;e.tracks.resize(1);Clip c;c.rate=44100;c.l.assign(44100*3,.1);c.r=c.l;e.tracks[0].clips.push_back(std::move(c));
 e.pauseToggle();float l[256],r[256];for(int i=0;i<12;++i)e.render(l,r,256);double beforePause=e.position.load();check(beforePause>.05,"Transport advanced before pause");
 e.pauseToggle();double paused=e.position.load();check(!e.playing.load(),"Transport is paused");check(std::abs(paused-beforePause)<1e-9,"Pause preserves exact current position");
 e.pauseToggle();check(e.playing.load(),"Transport resumes");for(int i=0;i<8;++i)e.render(l,r,256);double resumed=e.position.load();check(resumed>paused,"Resume continues forward from paused position");
 e.pauseToggle();check(std::abs(e.position.load()-resumed)<1e-9,"Second pause also preserves position");
 e.setLoop(.1,1.5,true);e.seek(.6);e.pauseToggle();for(int i=0;i<6;++i)e.render(l,r,256);double loopPause=e.position.load();e.pauseToggle();check(std::abs(e.position.load()-loopPause)<1e-9,"Pause inside loop preserves exact position");e.pauseToggle();check(std::abs(e.position.load()-loopPause)<1e-9,"Resume inside loop must not jump to loop start");
 // Natural completion must retain the actual end position instead of snapping
 // back to the stale anchor from the beginning of the pass.
 Engine finished;finished.rate=1000;finished.tracks.resize(1);Clip shortClip;shortClip.rate=1000;shortClip.l.assign(100,0.1);shortClip.r=shortClip.l;finished.tracks[0].clips.push_back(std::move(shortClip));
 finished.pauseToggle();float fl[256],fr[256];finished.render(fl,fr,256);check(!finished.playing.load(),"Playback stops at the end of the arrangement");check(std::abs(finished.position.load()-.1)<1e-9,"Natural completion preserves the final playhead position");check(std::abs(finished.anchor.load()-.1)<1e-9,"Natural completion updates the transport anchor");
 // Play/Stop: parar volta ao ponto onde o usuario clicou (e nao onde parou)
 {Engine s;s.tracks.resize(1);Clip c;c.rate=44100;c.l.assign(44100*3,.1);c.r=c.l;s.tracks[0].clips.push_back(std::move(c));
  s.seek(.5);s.toggle();for(int i=0;i<30;++i)s.render(l,r,256);check(s.position.load()>.6,"avancou");
  s.toggle();check(!s.playing.load()&&std::abs(s.position.load()-.5)<1e-9,"Stop volta ao ponto clicado");
  s.toggle();for(int i=0;i<10;++i)s.render(l,r,256);s.pauseToggle();double p=s.position.load();s.pauseToggle();for(int i=0;i<5;++i)s.render(l,r,256);s.toggle();
  check(std::abs(s.position.load()-.5)<1e-9,"Stop depois de pausa tambem volta ao ponto clicado");(void)p;
  s.seek(1.2);s.toggle();for(int i=0;i<10;++i)s.render(l,r,256);s.toggle();check(std::abs(s.position.load()-1.2)<1e-9,"Novo clique vira o novo ponto de retorno");}
 std::cout<<"Transport pause/resume, loop, and end-position tests passed\n";
}
