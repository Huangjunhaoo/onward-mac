#pragma once
// The highlighted row is editor-local. The loaded sound and its clean reference
// belong to the processor, so closing the window cannot clear pending edits.
class PresetSession {
    mutable juce::CriticalSection lock;
    std::vector<juce::AudioProcessorParameter*> tracked;
    std::vector<float> clean;
    juce::String title;
    int slot=-1;
    unsigned generation=0;
    std::vector<float> snapshot() const {
        std::vector<float> values;
        values.reserve(tracked.size());
        for(auto* p:tracked) values.push_back(p->getValue());
        return values;
    }
public:
    size_t parameterCount() const { return tracked.size(); }
    void initialise(juce::AudioProcessorValueTreeState& state) {
        for(auto* param:state.processor.getParameters()) {
            auto* ranged=dynamic_cast<juce::RangedAudioParameter*>(param);
            if(!ranged || state.getParameter(ranged->paramID)==nullptr)continue;
            tracked.push_back(param);
        }
    }
    struct Info { int pc; juce::String name; unsigned revision; };
    Info info() const {const juce::ScopedLock guard(lock);return {slot,title,generation};}
    void remember(int pc,juce::String name,const juce::String& encoded={}) {
        auto reference=snapshot();
        juce::MemoryBlock data;
        if(encoded.isNotEmpty() && data.fromBase64Encoding(encoded) && data.getSize()==reference.size()*sizeof(float))
            std::memcpy(reference.data(),data.getData(),data.getSize());
        const juce::ScopedLock guard(lock);
        slot=pc;title=std::move(name);clean=std::move(reference);++generation;
    }
    bool renameIfActive(int pc, const juce::String& newName) {
        const juce::ScopedLock guard(lock);
        if (slot != pc) return false;
        title = newName;
        ++generation;
        return true;
    }
    bool changed() const {
        const juce::ScopedLock guard(lock);
        if(slot<0 || clean.size()!=tracked.size())return false;
        for(size_t i=0;i<clean.size();++i)if(std::abs(clean[i]-tracked[i]->getValue())>.00001f)return true;
        return false;
    }
    void serialize(juce::ValueTree& tree) const {
        const juce::ScopedLock guard(lock);
        tree.setProperty("hsActive",slot,nullptr);
        tree.setProperty("hsName",title,nullptr);
        if(slot>=0)tree.setProperty("hsReference",juce::MemoryBlock(clean.data(),clean.size()*sizeof(float)).toBase64Encoding(),nullptr);
        else if(tree["hsReference"].toString().isNotEmpty())
            tree.removeProperty("hsReference",nullptr);
    }
};
