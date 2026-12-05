// Unit tests for the piano roll view model (zoom anchoring, clamping, bar paging, follow).
#include "PianoView.hpp"
#include <cassert>
#include <iostream>
using ash::PianoView;
static bool near(double a,double b,double eps=1e-9){return std::abs(a-b)<eps;}
int main(){
 const double left=62,top=84,W=1000,H=500;
 // zoomX keeps the beat under the cursor at the same pixel
 {PianoView v;v.pxPerBeat=80;v.viewStart=4;const double ax=400,b=v.xToBeat(ax,left);
  v.zoomX(2.,ax,left,W,H,64);assert(near(v.pxPerBeat,160)&&near(v.xToBeat(ax,left),b));
  v.zoomX(.5,ax,left,W,H,64);assert(near(v.pxPerBeat,80)&&near(v.xToBeat(ax,left),b));}
 // zoom limits
 {PianoView v;for(int i=0;i<40;i++)v.zoomX(2,500,left,W,H,16);assert(near(v.pxPerBeat,PianoView::maxPx));
  for(int i=0;i<40;i++)v.zoomX(.5,500,left,W,H,16);assert(near(v.pxPerBeat,PianoView::minPx));}
 // clamp: never scroll past the end; pattern shorter than the window stays at 0
 {PianoView v;v.pxPerBeat=100;v.viewStart=999;v.clamp(W,H,16);assert(near(v.viewStart,16-W/100.));
  v.viewStart=-5;v.clamp(W,H,16);assert(v.viewStart==0);
  v.pxPerBeat=10;v.viewStart=3;v.clamp(W,H,16);assert(v.viewStart==0);}
 // fit shows the whole pattern
 {PianoView v;v.viewStart=7;v.fit(W,16);assert(near(v.pxPerBeat*16,W)&&v.viewStart==0);
  v.fit(W,2);assert(near(v.pxPerBeat*2,W));}
 // bar paging (4/4 and 3/8 = 1.5 quarter notes... here 3 beats per bar)
 {PianoView v;v.pxPerBeat=W/4.;v.fit(W,16);v.pxPerBeat=W/4.;v.viewStart=0;
  v.pageBars(1,4,W,H,16);assert(near(v.viewStart,4)&&v.barAt(4)==1);
  v.pageBars(1,4,W,H,16);v.pageBars(1,4,W,H,16);assert(near(v.viewStart,12));
  v.pageBars(1,4,W,H,16);assert(near(v.viewStart,12));       // last page stays put
  v.pageBars(-1,4,W,H,16);assert(near(v.viewStart,8));
  for(int i=0;i<9;i++)v.pageBars(-1,4,W,H,16);assert(v.viewStart==0);
  v.showBar(2,3,W,H,12);assert(near(v.viewStart,6));}      // 3 beats per bar
 // follow pages to the playhead's bar only when it leaves the view
 {PianoView v;v.pxPerBeat=W/4.;v.viewStart=0;assert(!v.follow(3.5,4,W,H,16)&&v.viewStart==0);
  assert(v.follow(5.2,4,W,H,16)&&near(v.viewStart,4));assert(!v.follow(7.9,4,W,H,16));
  assert(v.follow(1.0,4,W,H,16)&&near(v.viewStart,0));}
 // pitch <-> y round trip over the whole MIDI range, at several zooms/scrolls
 for(double row:{9.,16.,31.})for(double sc:{0.,123.,777.}){PianoView v;v.rowH=row;v.scrollY=sc;v.clamp(W,H,4);
  for(int p=0;p<=127;p++){const double y=v.pitchTop(p,top);assert(v.pitchAt(y+row*.5,top)==p);}}
 // Note dragging follows the mouse: upward raises MIDI pitch, downward lowers it.
 {PianoView v;v.rowH=16;v.scrollY=0;const double y=v.pitchTop(60,top)+8;assert(v.dragPitchDelta(y,y-16,top)==1);assert(v.dragPitchDelta(y,y+16,top)==-1);assert(v.dragPitchDelta(y,y,top)==0);}
 // vertical zoom keeps the pitch under the cursor, and centring shows middle C
 {PianoView v;v.centerOnPitch(60,H);v.clamp(W,H,4);const double y=top+H*.5;const int p=v.pitchAt(y,top);assert(p>=59&&p<=61);
  v.zoomY(1.5,y,top,W,H,4);assert(v.pitchAt(y,top)==p);v.zoomY(.2,y,top,W,H,4);assert(near(v.rowH,PianoView::minRow));
  v.zoomY(50,y,top,W,H,4);assert(near(v.rowH,PianoView::maxRow));}
 // snapping and key colours
 assert(PianoView::snapFor(100)==.25&&PianoView::snapFor(40)==.5&&PianoView::snapFor(10)==1.);
 assert(near(PianoView::snapNearest(1.13,.25),1.25)&&near(PianoView::snapNearest(1.12,.25),1.));
 assert(PianoView::isBlackKey(61)&&!PianoView::isBlackKey(60)&&PianoView::isBlackKey(70)&&!PianoView::isBlackKey(0)&&PianoView::isBlackKey(1));
 std::cout<<"Piano view model passed\n";
}
