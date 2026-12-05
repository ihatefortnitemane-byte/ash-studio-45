#pragma once
#include <mutex>
#include "Engine.hpp"
#include "Project.hpp"
#include "PluginScanner.hpp"
namespace ash_host {
using namespace juce;
inline std::vector<PluginDescription> instrumentCatalogue(){
 std::vector<PluginDescription> out;
 auto file=ash_scan::cacheDir().getChildFile("plugin-catalog.xml");
 auto xml=XmlDocument::parse(file);
 if(xml) for(auto* x=xml->getFirstChildElement();x;x=x->getNextElement()){
  PluginDescription d;
  if(!d.loadFromXml(*x)||!d.isInstrument) continue;
  if(d.pluginFormatName!="VST3"&&d.pluginFormatName!="VST") continue;
  bool duplicate=false;
  for(const auto& a:out) if(a.pluginFormatName==d.pluginFormatName&&a.fileOrIdentifier==d.fileOrIdentifier&&a.name==d.name){duplicate=true;break;}
  if(!duplicate) out.push_back(std::move(d));
 }
 std::sort(out.begin(),out.end(),[](const PluginDescription& a,const PluginDescription& b){
  if(a.pluginFormatName!=b.pluginFormatName)return a.pluginFormatName<b.pluginFormatName;
  return a.name.compareIgnoreCase(b.name)<0;
 });
 return out;
}

// Dedicated VST instrument processor. MIDI is generated from the existing beat-based
// Piano Roll model and rendered by the plugin into stereo audio. This is deliberately
// separate from ExternalProcessor: instruments have MIDI input and may have no audio input.
class InstrumentProcessor final : public ash::InstrumentRenderer {
 std::unique_ptr<AudioPluginInstance> instance;
 AudioBuffer<float> audio{2,ash::hostBlock};
 MidiBuffer midi;
 double sampleRate=44100.0;
 std::array<bool,128> activeNotes{};
 bool prepared=false;
 std::mutex liveMutex;std::vector<std::array<int,3>> liveEvents; // {pitch, velocidade, ligada}
public:
 void liveNote(int pitch,int velocity,bool on) override {std::lock_guard<std::mutex> l(liveMutex);if(liveEvents.size()<256)liveEvents.push_back({pitch,velocity,on?1:0});}
 explicit InstrumentProcessor(std::unique_ptr<AudioPluginInstance> p):instance(std::move(p)){midi.ensureSize(8192);}
 ~InstrumentProcessor(){if(prepared)instance->releaseResources();}
 InstrumentProcessor(const InstrumentProcessor&)=delete;
 InstrumentProcessor& operator=(const InstrumentProcessor&)=delete;
 void prepare(double sr) override {if(prepared)instance->releaseResources();sampleRate=std::clamp(sr,8000.0,384000.0);instance->setRateAndBufferSizeDetails(sampleRate,ash::hostBlock);instance->setProcessingPrecision(AudioProcessor::singlePrecision);instance->prepareToPlay(sampleRate,ash::hostBlock);prepared=true;}
 void reset() override {
  // Flush every MIDI voice explicitly before resetting the plugin. Some VST3
  // instruments keep voices alive after a transport restart if they only receive
  // AudioProcessor::reset() (or if the final note-off landed on the block edge).
  if(prepared){
   midi.clear();
   for(int channel=1;channel<=16;++channel){
    midi.addEvent(MidiMessage::allNotesOff(channel),0);
    midi.addEvent(MidiMessage::allSoundOff(channel),0);
   }
   audio.clear();
   float* channels[]={audio.getWritePointer(0),audio.getWritePointer(1)};
   AudioBuffer<float> flushBlock(channels,2,ash::hostBlock);
   instance->processBlock(flushBlock,midi);
   midi.clear();
   instance->reset();
  }
  activeNotes.fill(false);
 }
 int parameterCount() const{return instance?instance->getParameters().size():0;}
 std::string parameterName(int i) const{if(!instance||i<0||i>=instance->getParameters().size())return {};auto* p=instance->getParameters()[i];return p?p->getName(96).toStdString():std::string{};}
 void setParameterNormalized(int i,double v){if(instance&&i>=0&&i<instance->getParameters().size())if(auto* p=instance->getParameters()[i])p->setValue(float(std::clamp(v,0.0,1.0)));}
 AudioPluginInstance& plugin(){return *instance;}
 Component* editor(){if(instance->hasEditor())if(auto* e=instance->createEditorIfNeeded())return e;return new GenericAudioProcessorEditor(*instance);}
 std::vector<uint8_t> state() override {MemoryBlock b;instance->getStateInformation(b);if(b.getSize()>16*1024*1024)throw std::runtime_error("Instrument state exceeds 16 MiB");auto* p=static_cast<const uint8_t*>(b.getData());return b.getSize()?std::vector<uint8_t>(p,p+b.getSize()):std::vector<uint8_t>{};}
 void restore(const std::vector<uint8_t>& b){if(!b.empty())instance->setStateInformation(b.data(),int(b.size()));}
 // Render [startBeat, startBeat + n*BPM/(60*sampleRate)) from a MIDI pattern.
 // The caller owns transport scheduling and mixes the returned stereo block.
 bool render(const ash::MidiPattern& pattern,double startBeat,double bpm,int n,float* left,float* right) override {
  if(!prepared||n<=0||n>ash::hostBlock||!left||!right)return false;
  const double beatsPerSample=std::clamp(bpm,20.0,400.0)/(60.0*sampleRate);
  const double endBeat=startBeat+n*beatsPerSample;
  midi.clear();
  for(const auto& note:pattern.notes){
   if(note.pitch<0||note.pitch>127||note.lengthBeats<=0)continue;
   const double noteStart=note.startBeat,noteEnd=noteStart+note.lengthBeats;
   if(noteStart>=endBeat||noteEnd<=startBeat)continue;
   const int on=std::clamp(int(std::llround((noteStart-startBeat)/beatsPerSample)),0,n-1);
   // JUCE MIDI events must address an actual sample in this block. An event at
   // offset n is outside [0,n) and may be silently discarded by a VST.
   const int off=std::clamp(int(std::llround((noteEnd-startBeat)/beatsPerSample)),0,n-1);
   if(noteStart>=startBeat){midi.addEvent(MidiMessage::noteOn(1,note.pitch,juce::uint8(note.velocity)),on);activeNotes[size_t(note.pitch)]=true;}
   else if(noteEnd>startBeat&&!activeNotes[size_t(note.pitch)]){midi.addEvent(MidiMessage::noteOn(1,note.pitch,juce::uint8(note.velocity)),0);activeNotes[size_t(note.pitch)]=true;}
   if(noteEnd<=endBeat){midi.addEvent(MidiMessage::noteOff(1,note.pitch),off);activeNotes[size_t(note.pitch)]=false;}
  }
  { // notas ao vivo (teclado MIDI / teclado do computador): entram no inicio do bloco
   std::unique_lock<std::mutex> liveLock(liveMutex,std::try_to_lock);
   if(liveLock.owns_lock()){for(const auto& ev:liveEvents)midi.addEvent(ev[2]?MidiMessage::noteOn(1,ev[0],juce::uint8(std::clamp(ev[1],1,127))):MidiMessage::noteOff(1,ev[0]),0);liveEvents.clear();}
  }
  audio.clear();
  float* channels[]={audio.getWritePointer(0),audio.getWritePointer(1)};
  AudioBuffer<float> block(channels,2,n);
  instance->processBlock(block,midi);
  for(int i=0;i<n;++i){left[i]=std::isfinite(block.getSample(0,i))?block.getSample(0,i):0.0f;right[i]=std::isfinite(block.getSample(1,i))?block.getSample(1,i):0.0f;}
  return true;
 }
};
inline std::shared_ptr<InstrumentProcessor> createInstrument(AudioPluginFormatManager& manager,const PluginDescription& d,double rate,String& error){
 if(!d.isInstrument){error="Selected VST is not an instrument";return {};}
 auto instance=manager.createPluginInstance(d,rate,ash::hostBlock,error);
 if(!instance)return {};
 if(instance->getTotalNumOutputChannels()<1){error="Instrument has no audio output";return {};}
 auto layout=instance->getBusesLayout();
 if(layout.outputBuses.isEmpty()){error="Instrument has no output bus";return {};}
 layout.outputBuses.set(0,AudioChannelSet::stereo());
 for(int i=1;i<layout.outputBuses.size();++i)layout.outputBuses.set(i,AudioChannelSet::disabled());
 if(!instance->setBusesLayout(layout)){error="Instrument does not support stereo output";return {};}
 return std::make_shared<InstrumentProcessor>(std::move(instance));
}

inline std::shared_ptr<InstrumentProcessor> createInstrument(AudioPluginFormatManager& manager,const ash::Track& track,double rate,String& error){
 auto xml=XmlDocument::parse(String::fromUTF8(track.instrumentDescription.c_str()));PluginDescription d;
 if(!xml||!d.loadFromXml(*xml)||!d.isInstrument){error="Invalid or unsupported instrument description";return {};}
 auto processor=createInstrument(manager,d,rate,error);if(processor)processor->restore(track.instrumentState);return processor;
}
inline void captureInstrument(ash::Track& t){if(t.instrument){t.instrumentState=t.instrument->state();t.instrument.reset();}}
inline int restoreInstrument(AudioPluginFormatManager& fm,ash::Track& t,double sr){
 if(t.instrumentDescription.empty())return 0;String error;try{t.instrument=createInstrument(fm,t,sr,error);if(t.instrument)t.instrument->prepare(sr);}catch(...){t.instrument.reset();}return t.instrument?0:1;
}
inline int restoreInstruments(AudioPluginFormatManager& fm,ash::Project& p,double sr){int failed=0;for(auto& t:p.tracks)failed+=restoreInstrument(fm,t,sr);return failed;}
inline std::vector<PluginDescription> catalogue(){
 std::vector<PluginDescription> out;auto file=ash_scan::cacheDir().getChildFile("plugin-catalog.xml");
 auto xml=XmlDocument::parse(file);
 if(xml){for(auto* x=xml->getFirstChildElement();x;x=x->getNextElement()){
  PluginDescription d;if(!d.loadFromXml(*x)||d.isInstrument)continue;
  if(d.pluginFormatName!="VST3"&&d.pluginFormatName!="VST")continue;
  bool duplicate=false;for(auto& a:out)if(a.pluginFormatName==d.pluginFormatName&&a.fileOrIdentifier==d.fileOrIdentifier&&a.name==d.name){duplicate=true;break;}
  if(!duplicate)out.push_back(std::move(d));
 }}
 std::sort(out.begin(),out.end(),[](const PluginDescription& a,const PluginDescription& b){if(a.pluginFormatName!=b.pluginFormatName)return a.pluginFormatName<b.pluginFormatName;return a.name.compareIgnoreCase(b.name)<0;});
 return out;
}
class Processor final:public ash::ExternalProcessor,private AudioPlayHead {
 std::unique_ptr<AudioPluginInstance> instance;AudioBuffer<double> audio64{2,ash::hostBlock};AudioBuffer<float> audio32{2,ash::hostBlock};MidiBuffer midi;bool doublePrecision=false;PositionInfo position;double rate=44100;bool prepared=false;
 Optional<PositionInfo> getPosition() const override{return position;}
public:
 explicit Processor(std::unique_ptr<AudioPluginInstance> p):instance(std::move(p)){instance->setPlayHead(this);midi.ensureSize(4096);}
 ~Processor() override{instance->setPlayHead(nullptr);if(prepared)instance->releaseResources();}
 void prepare(double sr) override{if(prepared)instance->releaseResources();prepared=false;rate=sr;doublePrecision=instance->supportsDoublePrecisionProcessing();instance->setProcessingPrecision(doublePrecision?AudioProcessor::doublePrecision:AudioProcessor::singlePrecision);instance->setRateAndBufferSizeDetails(sr,ash::hostBlock);instance->prepareToPlay(sr,ash::hostBlock);prepared=true;}
 void reset() override{if(prepared)instance->reset();}
 int parameterCount() const override{return instance?instance->getParameters().size():0;}
 std::string parameterName(int index) const override{if(!instance||index<0||index>=instance->getParameters().size())return {};auto* p=instance->getParameters()[index];return p?p->getName(96).toStdString():std::string{};}
 void setParameterNormalized(int index,double value) override{if(!instance||index<0||index>=instance->getParameters().size())return;if(auto* p=instance->getParameters()[index])p->setValue(float(std::clamp(value,0.0,1.0)));}
 void process(double* l,double* r,int n,double at,double bpm,int num,int den,bool playing) override{if(!prepared||n<=0||n>ash::hostBlock)return;position.setTimeInSeconds(at);position.setTimeInSamples(int64(std::llround(at*rate)));position.setBpm(bpm);position.setTimeSignature(AudioPlayHead::TimeSignature{num,den});position.setIsPlaying(playing);midi.clear();if(doublePrecision){std::copy_n(l,n,audio64.getWritePointer(0));std::copy_n(r,n,audio64.getWritePointer(1));double* channels[]={audio64.getWritePointer(0),audio64.getWritePointer(1)};AudioBuffer<double> block(channels,2,n);instance->processBlock(block,midi);for(int i=0;i<n;++i){double a=block.getSample(0,i),b=block.getSample(1,i);l[i]=std::isfinite(a)?a:0.0;r[i]=std::isfinite(b)?b:0.0;}}else{for(int i=0;i<n;++i){audio32.setSample(0,i,float(l[i]));audio32.setSample(1,i,float(r[i]));}float* channels[]={audio32.getWritePointer(0),audio32.getWritePointer(1)};AudioBuffer<float> block(channels,2,n);instance->processBlock(block,midi);for(int i=0;i<n;++i){double a=block.getSample(0,i),b=block.getSample(1,i);l[i]=std::isfinite(a)?a:0.0;r[i]=std::isfinite(b)?b:0.0;}}}
 std::vector<uint8_t> state() override{MemoryBlock b;instance->getStateInformation(b);if(b.getSize()>16*1024*1024)throw std::runtime_error("Plugin state exceeds 16 MiB");if(!b.getSize())return {};auto* p=static_cast<const uint8_t*>(b.getData());return {p,p+b.getSize()};}
 void restore(const std::vector<uint8_t>& b){if(!b.empty())instance->setStateInformation(b.data(),int(b.size()));}
 AudioPluginInstance& plugin(){return *instance;}
 Component* editor(){if(instance->hasEditor())if(auto* e=instance->createEditorIfNeeded())return e;return new GenericAudioProcessorEditor(*instance);}
};
inline std::shared_ptr<Processor> create(AudioPluginFormatManager& manager,const ash::Insert& f,double rate,String& error,bool offline=false){auto xml=XmlDocument::parse(String::fromUTF8(f.externalDescription.c_str()));PluginDescription d;if(!xml||!d.loadFromXml(*xml)||d.isInstrument){error="Invalid or unsupported effect description";return {};}auto instance=manager.createPluginInstance(d,rate,ash::hostBlock,error);if(!instance)return {};auto layout=instance->getBusesLayout();if(layout.inputBuses.isEmpty()||layout.outputBuses.isEmpty()){error="Effect has no audio input or output";return {};}for(int i=0;i<layout.inputBuses.size();i++)layout.inputBuses.set(i,i==0?AudioChannelSet::stereo():AudioChannelSet::disabled());for(int i=0;i<layout.outputBuses.size();i++)layout.outputBuses.set(i,i==0?AudioChannelSet::stereo():AudioChannelSet::disabled());if(!instance->setBusesLayout(layout)||instance->getTotalNumInputChannels()!=2||instance->getTotalNumOutputChannels()!=2){error="This preview requires a stereo input and stereo output";return {};}instance->setNonRealtime(offline);auto p=std::make_shared<Processor>(std::move(instance));p->restore(f.externalState);p->prepare(rate);return p;}
inline void capture(ash::Track& t){for(auto& f:t.fx)if(f.external){f.externalState=f.external->state();f.external.reset();}}
inline int restoreTrack(AudioPluginFormatManager& fm,ash::Track& t,double sr,bool offline=false){int failed=0;for(auto& f:t.fx)if(!f.externalDescription.empty()){String error;try{f.external=create(fm,f,sr,error,offline);}catch(...){f.external.reset();}if(!f.external)++failed;}return failed;}
inline int restoreProject(AudioPluginFormatManager& fm,ash::Project& p,double sr,bool offline=false){int failed=restoreTrack(fm,p.master,sr,offline);for(auto& t:p.tracks){failed+=restoreTrack(fm,t,sr,offline);failed+=restoreInstrument(fm,t,sr);}return failed;}
}
