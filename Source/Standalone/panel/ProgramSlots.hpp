#pragma once
#include "FieldGuidePresets.hpp"
#include "OnwardState.hpp"
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>

namespace onward {
constexpr int programCount = 128;
inline juce::String programLabel(int program) { return "PC " + juce::String(program); }

inline juce::File settingsFolder() {
#ifdef ONWARD_TEST_LIBRARY
    return juce::File(juce::SystemStats::getEnvironmentVariable("ONWARD_TEST_LIBRARY",{}));
#endif
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support/Chicken Chukka/Onward");
}
inline juce::File programFile(int program) {
    return settingsFolder().getChildFile("Programs")
        .getChildFile(juce::String(program).paddedLeft('0', 3) + ".filterstate");
}
inline juce::File hiddenGuideSlot(int pc) {
    return programFile(pc).withFileExtension(".guide-hidden");
}
inline std::unique_ptr<juce::XmlElement> readSlot(int pc,bool metadataOnly=false) {
    auto file = programFile(pc);
    if(!file.exists()){
        if(const auto* recipe=guideRecipe(pc);recipe && !hiddenGuideSlot(pc).exists())
            return guideSlot(*recipe,metadataOnly);
        return {};
    }
    juce::MemoryBlock data;
    if (file.getSize() > 1024 * 1024 || !file.loadFileAsData(data)) return {};
    auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize()));
    if (!xml || !internalSound(*xml) || !xml->hasTagName("OnwardStudy576")) return {};
    return xml;
}
enum class SlotWrite { newSlot, update, selectedSlot };
class SlotLock final {
    const int fd;
public:
    explicit SlotLock(const juce::File& folder)
      : fd(::open(folder.getChildFile(".slot-write.lock").getFullPathName().toRawUTF8(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600)) {}
    bool acquired()const{return fd>=0 && ::flock(fd,LOCK_EX|LOCK_NB)==0;}
    ~SlotLock(){if(fd>=0)::close(fd);}
    SlotLock(const SlotLock&)=delete;
};
inline bool readSlotBytes(int pc,juce::MemoryBlock& data) {
    const auto file=programFile(pc);
    if(file.exists())return file.getSize()<=1024*1024 && file.loadFileAsData(data);
    if(auto xml=readSlot(pc)){
        juce::AudioProcessor::copyXmlToBinary(*xml,data);
        return true;
    }
    return false;
}
inline bool slotMatches(int pc,const juce::MemoryBlock& expected) {
    juce::MemoryBlock current;
    return readSlotBytes(pc,current) && current==expected;
}
inline bool trashSlot(int pc,const juce::MemoryBlock& expected) {
    if(!juce::isPositiveAndBelow(pc,programCount))return false;
    const auto file=programFile(pc);
    if(file.getParentDirectory().createDirectory().failed())return false;
    SlotLock lock(file.getParentDirectory());
    if(!lock.acquired() || !slotMatches(pc,expected))return false;
    if(guideRecipe(pc) && hiddenGuideSlot(pc).create().failed())return false;
    return !file.exists() || file.moveToTrash();
}
inline bool renameSlot(int pc, const juce::MemoryBlock& expected, const juce::String& name) {
    if (!juce::isPositiveAndBelow(pc, programCount) || expected.getSize() > 1024*1024 ||
        name.trim().isEmpty() || name.length() > 64) return false;
    const auto file = programFile(pc);
    if(file.getParentDirectory().createDirectory().failed())return false;
    SlotLock lock(file.getParentDirectory());
    if (!lock.acquired() || !slotMatches(pc, expected)) return false;
    auto xml = juce::AudioProcessor::getXmlFromBinary(expected.getData(), static_cast<int>(expected.getSize()));
    if (!xml || !(xml->hasTagName("OnwardStudy576")||xml->hasTagName("OnwardGlitch"))) return false;
    xml->setAttribute("presetName", name.trim());
    juce::MemoryBlock renamed;
    juce::AudioProcessor::copyXmlToBinary(*xml, renamed);
    juce::TemporaryFile temp(file);
    return temp.getFile().replaceWithData(renamed.getData(), renamed.getSize()) &&
           temp.overwriteTargetFileWithTemporary();
}
inline bool writeSlot(int pc, juce::XmlElement& xml, juce::String name,SlotWrite mode) {
    if (!juce::isPositiveAndBelow(pc, programCount)) return false;
    for(auto key:{"inputChannel","hsActive","hsName","hsReference","panelLiveValues","pedalSlot","pedalPrograms"})xml.removeAttribute(key);
    xml.setAttribute("presetName", name.trim().substring(0,64));
    auto target = programFile(pc);
    if (target.getParentDirectory().createDirectory().failed()) return false;
    SlotLock lock(target.getParentDirectory());
    if(!lock.acquired() || (mode==SlotWrite::update && !target.existsAsFile()))return false;
    if(mode==SlotWrite::newSlot && readSlot(pc,true))return false;
    juce::MemoryBlock data;
    diskSound(xml);
    juce::AudioProcessor::copyXmlToBinary(xml, data);
    juce::TemporaryFile temporary(target);
    if(!temporary.getFile().replaceWithData(data.getData(),data.getSize())) return false;
    if(mode==SlotWrite::newSlot) return ::link(temporary.getFile().getFullPathName().toRawUTF8(),target.getFullPathName().toRawUTF8())==0;
    return temporary.overwriteTargetFileWithTemporary();
}
inline bool storeProgram(int pc, juce::AudioProcessor& processor, juce::String name,SlotWrite mode) {
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(), int(state.getSize()));
    return xml && writeSlot(pc, *xml, name,mode);
}
// Existing callers use newOnly for exclusive creation.
inline bool storeProgram(int pc,juce::AudioProcessor& processor,juce::String name={},bool newOnly=false) {
    return storeProgram(pc,processor,name,newOnly?SlotWrite::newSlot:SlotWrite::selectedSlot);
}
inline bool writeSlot(int pc,juce::XmlElement& xml,juce::String name,bool newOnly=false) {
    return writeSlot(pc,xml,name,newOnly?SlotWrite::newSlot:SlotWrite::selectedSlot);
}
inline int loadChannel() {
    auto file = settingsFolder().getChildFile("MIDI Input Channel.txt");
    return file.existsAsFile() ? juce::jlimit(0,16,file.loadFileAsString().getIntValue()) : 2;
}
inline bool storeChannel(int channel) {
    if (settingsFolder().createDirectory().failed()) return false;
    return settingsFolder().getChildFile("MIDI Input Channel.txt").replaceWithText(juce::String(channel));
}
}
