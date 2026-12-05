// Split Drum Rack by Channel (FL Studio style) + MP3 export helpers.
#include "Engine.hpp"
#include "ExportUtils.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
static void check(bool b,const char* m){if(!b){std::cerr<<m<<"\n";std::exit(1);}}
int main(){
 using namespace ash;
 const double sr=44100;
 // --- rack split ---
 {
  Engine e; e.rate=sr; e.tempo=120;
  MidiPattern p; p.name="Beat"; p.lengthSteps=32; p.stepsPerBeat=4;
  for(int i=0;i<2;++i){InstrumentChannel c;c.name=i?"Snare":"Kick";c.sampleRate=sr;c.sampleName=c.name;
   std::vector<double> imp(2000,0.0); for(int s=0;s<100;++s) imp[size_t(s)]=i?0.25:0.5; c.sampleL=imp; c.sampleR=imp; p.channels.push_back(c);}
  p.notes.push_back(MidiNote{0.0,0.25,36,100,false});
  p.notes.push_back(MidiNote{1.0,0.25,38,100,false});
  p.notes.push_back(MidiNote{2.5,0.25,36,64,false});
  e.midiPatterns.push_back(p);
  Track t{"Drum Rack"}; Clip c; c.name="Beat"; c.rate=sr; c.start=1.0; c.midiClip=true; c.midiPatternIndex=0; c.midiDuration=8; c.midiTempo=120;
  t.clips.push_back(c); e.tracks.push_back(std::move(t));
  std::string err; const int created=splitRackByChannel(e,0,1.0,err);
  check(created==2,"split creates one track per non-empty channel");
  check(err.empty(),"no error on split");
  check(e.tracks.size()==3,"original track kept + 2 split tracks");
  check(e.midiPatterns.size()==3,"one pattern per split channel");
  // Split tracks are sampler tracks rooted at the channel pitch.
  check(e.tracks[1].samplerTrack&&e.tracks[1].samplerLoaded&&e.tracks[1].samplerRoot==36,"kick split is a sampler track rooted at 36");
  check(e.tracks[2].samplerTrack&&e.tracks[2].samplerRoot==38,"snare split is a sampler track rooted at 38");
  check(e.tracks[1].name=="Drum Rack - Kick"&&e.tracks[2].name=="Drum Rack - Snare","split track names");
  check(e.midiPatterns[1].notes.size()==2&&e.midiPatterns[2].notes.size()==1,"split patterns keep only their channel's notes");
  check(e.midiPatterns[1].notes[0].pitch==36&&e.midiPatterns[2].notes[0].pitch==38,"split pattern pitches");
  // Mute the original: the split tracks alone still play kick/snare on time.
  e.tracks[0].mute=true;
  e.seek(0); e.toggle();
  std::vector<float> l(256),r(256),out(size_t(4*sr),0);
  for(int o=0;o<int(4*sr);o+=256){e.render(l.data(),r.data(),256);for(int i=0;i<256&&o+i<int(4*sr);++i)out[size_t(o+i)]=l[size_t(i)];}
  e.toggle();
  auto peakNear=[&](double t0,double t1){double pk=0;for(int i=int(t0*sr);i<int(t1*sr)&&i<int(out.size());++i)pk=std::max(pk,std::abs(double(out[size_t(i)])));return pk;};
  check(std::abs(peakNear(1.0,1.01)-0.5*100.0/127.0)<0.02,"split kick plays at 1.0 s");
  check(std::abs(peakNear(1.5,1.51)-0.25*100.0/127.0)<0.02,"split snare plays at 1.5 s");
  // Key benefit: moving a split note off its channel pitch still sounds
  // (transposed). On the old single rack track pitch 48 matched no channel.
  e.midiPatterns[1].notes[0].pitch=48;
  e.seek(0); e.toggle();
  std::fill(out.begin(),out.end(),0.f);
  for(int o=0;o<int(4*sr);o+=256){e.render(l.data(),r.data(),256);for(int i=0;i<256&&o+i<int(4*sr);++i)out[size_t(o+i)]=l[size_t(i)];}
  e.toggle();
  check(peakNear(1.0,1.01)>0.1,"transposed split note (pitch 48) still sounds");
 }
 // --- split with nothing to split ---
 {
  Engine e; e.rate=sr; e.tempo=120;
  MidiPattern p; p.name="Empty"; e.midiPatterns.push_back(p);
  std::string err; check(splitRackByChannel(e,0,0.0,err)==0&&!err.empty(),"empty pattern: 0 tracks + error");
  check(splitRackByChannel(e,99,0.0,err)==0&&!err.empty(),"invalid pattern index: 0 tracks + error");
 }
 // --- MP3 export helpers (no ffmpeg needed) ---
 // Round 2: MP3 is encoded in-process (Shine); there is no ffmpeg fallback
 // anymore, so the export messages are short PT-BR strings and the full
 // reason goes to a dialog (see Studio::exportFail in Main.cpp).
 check(exportMp3SuccessMessage("Beat.mp3")=="MP3 exportado: Beat.mp3","MP3 success message is PT-BR");
 check(exportWavSuccessMessage("Beat.wav")=="Exportado: Beat.wav","WAV success message is PT-BR");
 check(exportFailedShortMessage()=="Falha na exportação","failed-export status is short PT-BR");
 std::cout<<"Rack split by channel + MP3 export helpers passed\n";
}
