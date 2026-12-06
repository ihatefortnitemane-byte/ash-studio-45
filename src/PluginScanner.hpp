#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>
namespace ash_scan {
using namespace juce;
inline File cacheDir(){auto f=File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("ASH Studio 45");f.createDirectory();return f;}
// Round 28: ver Main.cpp (ashUseNativeDialog) — no Linux, forca o navegador interno do JUCE:
// o dialogo nativo (zenity/kdialog) morre silenciosamente sob o AppImage.
inline bool ashUseNativeDialog(){
#if JUCE_LINUX
 return false;
#else
 return true;
#endif
}
// Run only in a separate application process. A broken plugin cannot take the DAW down.
inline int scanOne(const String& format,const String& path,const String& output){AudioPluginFormatManager fm;fm.addDefaultFormats();XmlElement xml("SCAN");for(auto* f:fm.getFormats())if(f->getName()==format){OwnedArray<PluginDescription> types;f->findAllTypesForFile(types,path);for(auto* d:types)xml.addChildElement(d->createXml().release());xml.setAttribute("status",types.isEmpty()?"No plugin description":"OK");return xml.writeTo(File(output))?0:3;}xml.setAttribute("status","Format unavailable");xml.writeTo(File(output));return 2;}
// Formats the DAW hosts. AudioUnit is macOS-only: JUCE registers the
// AudioUnitPluginFormat in addDefaultFormats() only when JUCE_PLUGINHOST_AU=1.
// AU discovery needs no folders — the format enumerates the system component
// registry in searchPathsForPlugins() (its getDefaultLocationsToSearch() is empty).
inline bool isHostedFormat(const String& name){
#if JUCE_MAC
 return name=="VST3"||name=="VST"||name=="AudioUnit";
#else
 return name=="VST3"||name=="VST";
#endif
}
struct Candidate{String format,path;bool verify=true;};
class Manager : public Component, private Timer {
 TextButton scan{"Scan installed plugins"},cancel{"Cancel"},folder{"Add folder..."};Label header,customLabel,status;TextEditor paths,report;std::unique_ptr<FileChooser> chooser;std::vector<Candidate> candidates;size_t index=0;int verified=0,unverified=0,failed=0;std::unique_ptr<ChildProcess> child;File result;double started=0;std::unique_ptr<XmlElement> catalog;
 void log(const String& line){report.setText(report.getText()+line+"\n",false);report.moveCaretToEnd(false);}
 void addCandidate(String format,String path,bool verify){for(auto& c:candidates)if(c.format==format&&c.path==path)return;candidates.push_back({format,path,verify});}
 FileSearchPath standardVST2(){FileSearchPath p;auto home=File::getSpecialLocation(File::userHomeDirectory);
 #if JUCE_LINUX
 p.add(home.getChildFile(".vst"));p.add(home.getChildFile(".lxvst"));p.add(File("/usr/lib/vst"));p.add(File("/usr/local/lib/vst"));p.add(File("/usr/lib64/vst"));p.add(File("/usr/local/lib64/vst"));
 #elif JUCE_WINDOWS
 p.add(File::getSpecialLocation(File::globalApplicationsDirectory).getChildFile("VstPlugins"));p.add(File::getSpecialLocation(File::globalApplicationsDirectory).getChildFile("Steinberg/VstPlugins"));
 #elif JUCE_MAC
 p.add(home.getChildFile("Library/Audio/Plug-Ins/VST"));p.add(File("/Library/Audio/Plug-Ins/VST"));
 #endif
 return p;}
 void begin(){if(isTimerRunning())return;report.clear();candidates.clear();index=0;verified=unverified=failed=0;catalog=std::make_unique<XmlElement>("ASH45_PLUGIN_CATALOG");AudioPluginFormatManager fm;fm.addDefaultFormats();FileSearchPath extras(paths.getText());bool hasVST2=false;for(auto* f:fm.getFormats()){String name=f->getName();if(!isHostedFormat(name))continue;if(name=="VST")hasVST2=true;auto search=f->getDefaultLocationsToSearch();for(int i=0;i<extras.getNumPaths();i++)search.addIfNotAlreadyThere(extras[i]);
 #if JUCE_LINUX
 auto home=File::getSpecialLocation(File::userHomeDirectory);search.addIfNotAlreadyThere(home.getChildFile(name=="VST3"?".vst3/yabridge":".vst/yabridge"));
 #endif
 for(auto& path:f->searchPathsForPlugins(search,true,false))addCandidate(name,path,true);}
 if(!hasVST2){auto search=standardVST2();for(int i=0;i<extras.getNumPaths();i++)search.addIfNotAlreadyThere(extras[i]);for(int i=0;i<search.getNumPaths();i++){
 #if JUCE_WINDOWS
 auto files=search[i].findChildFiles(File::findFiles,true,"*.dll");
 #elif JUCE_MAC
 auto files=search[i].findChildFiles(File::findDirectories,true,"*.vst");
 #else
 auto files=search[i].findChildFiles(File::findFiles,true,"*.so");
 #endif
 for(auto& file:files)addCandidate("VST2 candidate",file.getFullPathName(),false);}}
 log("Detected "+String(int(candidates.size()))+" candidate files. Scanning verifies metadata, not live insert compatibility.");if(!hasVST2)log("VST2 SDK not enabled: VST2 files are inventoried only.");scan.setEnabled(false);folder.setEnabled(false);cancel.setEnabled(true);startTimer(80);}
 void finish(bool complete){stopTimer();if(child){child->kill();child.reset();}if(result!=File())result.deleteFile();result=File();scan.setEnabled(true);folder.setEnabled(true);cancel.setEnabled(false);String summary=String(verified)+" plugin descriptions, "+String(unverified)+" unverified files, "+String(failed)+" failed files";status.setText((complete?"Finished: ":"Cancelled: ")+summary,dontSendNotification);log(summary);if(complete){catalog->writeTo(cacheDir().getChildFile("plugin-catalog.xml"));cacheDir().getChildFile("plugin-scan.txt").replaceWithText(report.getText());}}
 void timerCallback() override{if(child){if(child->isRunning()&&Time::getMillisecondCounterHiRes()-started<30000)return;bool timedOut=child->isRunning();if(timedOut)child->kill();child.reset();auto xml=timedOut?std::unique_ptr<XmlElement>{}:XmlDocument::parse(result);auto c=candidates[index];if(xml&&xml->getStringAttribute("status")=="OK"){for(auto* item=xml->getFirstChildElement();item;item=item->getNextElement()){PluginDescription d;if(d.loadFromXml(*item)){++verified;log("[OK] "+d.name+" | "+d.manufacturerName+" | "+d.pluginFormatName+(d.isInstrument?" | instrument":" | effect"));catalog->addChildElement(d.createXml().release());}}}else{++failed;log("[FAILED] "+c.path+" | "+(timedOut?String("timeout"):xml?xml->getStringAttribute("status"):String("crash or no result")));}result.deleteFile();result=File();++index;}if(index>=candidates.size()){finish(true);return;}auto& c=candidates[index];status.setText("Scanning "+String(int(index+1))+" / "+String(int(candidates.size()))+": "+File(c.path).getFileName(),dontSendNotification);if(!c.verify){++unverified;log("[UNVERIFIED VST2] "+c.path);++index;return;}result=File::createTempFile(".xml");StringArray args{File::getSpecialLocation(File::currentExecutableFile).getFullPathName(),"--ash-scan-one",c.format,c.path,result.getFullPathName()};child=std::make_unique<ChildProcess>();started=Time::getMillisecondCounterHiRes();if(!child->start(args,0)){++failed;log("[FAILED] Could not start scanner: "+c.path);child.reset();result.deleteFile();result=File();++index;}}
 public:Manager(){setSize(720,500);for(auto* b:{&scan,&cancel,&folder})addAndMakeVisible(*b);for(auto* l:{&header,&customLabel,&status}){addAndMakeVisible(*l);l->setColour(Label::textColourId,Colours::white);}
#if JUCE_MAC
header.setText("A$H Plugin Manager - VST2 / VST3 / AU",dontSendNotification);
#else
header.setText("A$H Plugin Manager - VST2 / VST3",dontSendNotification);
#endif
header.setFont(Font(20.0f));customLabel.setText("Additional folders (semicolon separated)",dontSendNotification);addAndMakeVisible(paths);paths.setText(cacheDir().getChildFile("plugin-paths.txt").loadFileAsString(),false);addAndMakeVisible(report);report.setMultiLine(true);report.setReadOnly(true);report.setScrollbarsShown(true);report.setText(cacheDir().getChildFile("plugin-scan.txt").loadFileAsString());if(report.getText().isEmpty())
#if JUCE_MAC
report.setText("Scan to locate installed VST3, VST2 and Audio Unit plugins. Audio Units are listed from the system registry.");
#else
report.setText("Scan to locate Linux VST3 and yabridge wrappers. VST2 validation requires a legacy SDK build.");
#endif
scan.onClick=[this]{cacheDir().getChildFile("plugin-paths.txt").replaceWithText(paths.getText());begin();};cancel.onClick=[this]{finish(false);};cancel.setEnabled(false);folder.onClick=[this]{chooser=std::make_unique<FileChooser>("Choose plugin folder",File::getSpecialLocation(File::userHomeDirectory),"*",ash_scan::ashUseNativeDialog());chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,[safe=Component::SafePointer<Manager>(this)](const FileChooser& c){if(!safe)return;auto f=c.getResult();if(f.isDirectory()){String text=safe->paths.getText();if(text.isNotEmpty())text+=";";safe->paths.setText(text+f.getFullPathName());}});};}
 ~Manager() override{stopTimer();if(child)child->kill();if(result!=File())result.deleteFile();}
 void resized() override{auto a=getLocalBounds().reduced(14);header.setBounds(a.removeFromTop(30));customLabel.setBounds(a.removeFromTop(24));auto row=a.removeFromTop(30);folder.setBounds(row.removeFromRight(125));paths.setBounds(row.reduced(2));auto buttons=a.removeFromTop(36);scan.setBounds(buttons.removeFromLeft(200).reduced(2));cancel.setBounds(buttons.removeFromLeft(95).reduced(2));status.setBounds(a.removeFromBottom(30));report.setBounds(a.reduced(2));}
 void paint(Graphics& g) override{g.fillAll(Colour(0xff55575a));}
};
inline void openManager(){DialogWindow::LaunchOptions o;o.dialogTitle="A$H Plugin Manager";o.dialogBackgroundColour=Colour(0xff55575a);o.content.setOwned(new Manager);o.useNativeTitleBar=true;o.escapeKeyTriggersCloseButton=true;o.resizable=true;o.launchAsync();}
}
