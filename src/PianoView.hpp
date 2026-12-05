#pragma once
#include <algorithm>
#include <cmath>
namespace ash {
// View model of the piano roll (zoom, scroll, bar paging). Pure arithmetic with no JUCE
// dependency, so it can be unit-tested. Beats are quarter notes; pitches are MIDI 0..127.
struct PianoView {
 static constexpr double minPx=6,maxPx=900,minRow=7,maxRow=40;
 static constexpr int topPitch=127;
 double viewStart=0;   // first visible beat
 double pxPerBeat=80;  // horizontal zoom
 double rowH=16;       // vertical zoom (pixels per semitone)
 double scrollY=0;     // pixels scrolled down from pitch 127
 double visibleBeats(double gridW) const {return gridW/pxPerBeat;}
 double beatToX(double beat,double left) const {return left+(beat-viewStart)*pxPerBeat;}
 double xToBeat(double x,double left) const {return viewStart+(x-left)/pxPerBeat;}
 double pitchTop(int pitch,double top) const {return top+(topPitch-pitch)*rowH-scrollY;}
 int pitchAt(double y,double top) const {return topPitch-int(std::floor((y-top+scrollY)/rowH));}
 // Dragging a note upward must increase its MIDI pitch.
 int dragPitchDelta(double startY,double currentY,double top) const {return pitchAt(currentY,top)-pitchAt(startY,top);}
 void clamp(double gridW,double gridH,double totalBeats){
  pxPerBeat=std::clamp(pxPerBeat,minPx,maxPx);rowH=std::clamp(rowH,minRow,maxRow);
  viewStart=std::clamp(viewStart,0.,std::max(0.,totalBeats-visibleBeats(gridW)));
  scrollY=std::clamp(scrollY,0.,std::max(0.,128*rowH-gridH));
 }
 // Zoom keeping the beat under anchorX fixed on screen.
 void zoomX(double factor,double anchorX,double left,double gridW,double gridH,double totalBeats){
  const double anchor=xToBeat(anchorX,left);pxPerBeat=std::clamp(pxPerBeat*factor,minPx,maxPx);
  viewStart=anchor-(anchorX-left)/pxPerBeat;clamp(gridW,gridH,totalBeats);
 }
 // Vertical zoom keeping the pitch under anchorY fixed on screen.
 void zoomY(double factor,double anchorY,double top,double gridW,double gridH,double totalBeats){
  const double anchor=(anchorY-top+scrollY)/rowH;rowH=std::clamp(rowH*factor,minRow,maxRow);
  scrollY=anchor*rowH-(anchorY-top);clamp(gridW,gridH,totalBeats);
 }
 void fit(double gridW,double totalBeats){pxPerBeat=std::clamp(gridW/std::max(totalBeats,1.),minPx,maxPx);viewStart=0;}
 void centerOnPitch(int pitch,double gridH){scrollY=(topPitch-pitch+.5)*rowH-gridH*.5;}
 int barAt(double beatsPerBar) const {return int(std::floor(viewStart/beatsPerBar+1e-9));}  // 0-based first visible bar
 void showBar(int bar,double beatsPerBar,double gridW,double gridH,double totalBeats){
  viewStart=std::max(0,bar)*beatsPerBar;clamp(gridW,gridH,totalBeats);
 }
 void pageBars(int delta,double beatsPerBar,double gridW,double gridH,double totalBeats){
  showBar(barAt(beatsPerBar)+delta,beatsPerBar,gridW,gridH,totalBeats);
 }
 // Keeps the playhead visible by paging to its bar. Returns true if the view moved.
 bool follow(double beat,double beatsPerBar,double gridW,double gridH,double totalBeats){
  if(beat>=viewStart&&beat<viewStart+visibleBeats(gridW))return false;
  const double before=viewStart;showBar(int(std::floor(beat/beatsPerBar+1e-9)),beatsPerBar,gridW,gridH,totalBeats);
  return viewStart!=before;
 }
 static double snapFor(double px){return px>=64?.25:px>=32?.5:1.;}
 static double snapNearest(double beat,double grid){return std::floor(beat/grid+.5)*grid;}
 static bool isBlackKey(int pitch){const int pc=((pitch%12)+12)%12;return pc==1||pc==3||pc==6||pc==8||pc==10;}
};
}
