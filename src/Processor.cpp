#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "Engine.hpp"
#include "FreezeEngine.hpp"
#include "PerformanceControls.hpp"
#include "Theme.hpp"
#include "MidiClock.hpp"
#include "HostTimeline.hpp"
#include "MonitorClick.hpp"
#include "PresetDrawer.hpp"

namespace {
using APVTS=juce::AudioProcessorValueTreeState;
constexpr auto count=std::size(spec);
const auto ink=juce::Colour(0xff232a27), moss=juce::Colour(0xff465d50), paper=juce::Colour(0xffebe9de),
           card=juce::Colour(0xfff6f4e9), amber=juce::Colour(0xffccac5e);
bool bipolar(const juce::String& id){return id=="octave"||id=="texture"||id=="filter";}
int signedPercent(float raw){return juce::roundToInt((raw-64.f)*100.f/(raw<64.f?64.f:63.f));}
juce::String signedText(float raw){
    int v=signedPercent(raw);return (v>0?juce::String("+"):juce::String())+juce::String(v)+"%";
}
float signedValue(const juce::String& text){
    float v=juce::jlimit(-100.f,100.f,text.getFloatValue());return std::round(64.f+v*(v<0?64.f:63.f)/100.f);
}
void configureBipolarSlider(juce::Slider& slider){
    // MIDI has 64 steps below neutral and 63 above it. Keep raw CC64 exactly
    // at the visual centre, without changing stored values or the DSP mapping.
    slider.setNormalisableRange(juce::NormalisableRange<double>(0,127,
        [](double,double,double p){return p<=.5?p*128.:64.+(p-.5)*126.;},
        [](double,double,double v){return v<=64?v/128.:.5+(v-64.)/126.;},
        [](double,double,double v){return std::round(std::clamp(v,0.,127.));}));
    slider.setDoubleClickReturnValue(true,64);
}
// Measured free-running loop periods, in milliseconds, at five physical Size positions.
constexpr std::array<float,5> measuredCC{0,32,64,96,127};
constexpr std::array<float,5> sensitivityFloorDb{-12,-40,-42,-44,-60};
float mapMeasuredControl(float value,const std::array<float,5>& from,const std::array<float,5>& to){
    const auto upper=std::lower_bound(from.begin()+1,from.end()-1,value);
    const size_t i=size_t(upper-from.begin());
    const float fraction=std::clamp((value-from[i-1])/(from[i]-from[i-1]),0.f,1.f);
    return to[i-1]+fraction*(to[i]-to[i-1]);
}
APVTS::ParameterLayout makeLayout(bool plugin){
    APVTS::ParameterLayout layout;
    for(size_t i=0;i<count;++i){
        // Keep 0.2.31 automation indices stable. Freeze controls are appended below.
        if(i==3 || i==7)continue;
        const auto& p=spec[i];
        auto name=juce::String(p.label);
        if(juce::String(p.id)=="timeMs")name="Size (ms)";
        if(juce::String(p.id)=="timeNote")name="Size (note)";
        if(*p.choices){
            auto options=juce::StringArray::fromTokens(p.choices,"|","");
            layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(p.id,1),name,options,int(p.initial)));
        }else if(bipolar(p.id)){
            auto attrs=juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v,int){return signedText(v);})
                           .withValueFromStringFunction(signedValue);
            layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(p.id,1),name,juce::NormalisableRange<float>(0,127,1),p.initial,attrs));
        }else layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(p.id,1),name,
                        juce::NormalisableRange<float>(p.lo,p.hi,p.step),p.initial));
    }
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("manual",1),"Manual capture",false));
    if(plugin){
        layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("click",1),"Metronome",false));
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("clickDb",1),"Click level",juce::NormalisableRange<float>(-60,0,.5f),-30.f,"dB"));
    }
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("inputDb",1),"Input dB",juce::NormalisableRange<float>(-36,12,.1f),0.f,"dB"));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("miso",1),"MISO",false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("freezeOn",1),"Freeze",true));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("freezeDb",1),"Freeze level",juce::NormalisableRange<float>(-36,0,.1f),-6.f,"dB"));
    for(const auto& option:onward::performance::settings) {
        if(option.hi==1)
            layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(option.id,1),option.label,option.initial!=0));
        else layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(option.id,1),option.label,
                    juce::NormalisableRange<float>(option.lo,option.hi,option.step),option.initial));
    }
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("misoRight",1),"Use input 2 for MISO",false));
    return layout;
}
class OnwardProcessor final:public juce::AudioProcessor, private juce::Timer {
    std::unique_ptr<Engine> core,rightCore;
    std::unique_ptr<onward::freeze::Engine> freezeCore;
    juce::SmoothedValue<float> freezeTrim;
    std::atomic<float>* freezeDb=nullptr;
    juce::SmoothedValue<float> inputGain,postGain,monoFromLeft,monoFromRight,muteGain;
    std::atomic<float> *inputDb=nullptr,*miso=nullptr,*misoRight=nullptr;
    std::array<std::atomic<float>*,count> values{};
    std::atomic<int> requested{-1},current{0};
    std::array<std::atomic<float>*,onward::performance::settingCount> extra{};
    onward::performance::Options options{};
    onward::performance::Knobs physical{}, effective{};
    onward::performance::Modulation modulation;
    std::array<onward::performance::Ducking,2> ducking;
    onward::performance::Release release[2];
    juce::SmoothedValue<float> padBalance;
    std::atomic<bool> panelTap{false};
    int64_t lastTap=-1;
    juce::MemoryBlock livePanel;
    juce::CriticalSection liveLock;
    // The audio thread only posts commands. Serialization and disk I/O are
    // serviced by the message-thread timer, in incoming MIDI order.
    struct ProgramCommand {int number=0;bool save=false;};
    juce::AbstractFifo programQueue{128};
    std::array<ProgramCommand,128> programCommands{};
    void postProgram(int number,bool save){
        auto slot=programQueue.write(1);
        if(slot.blockSize1)programCommands[size_t(slot.startIndex1)]={number,save};
    }
    void snapshotLive(){
        const juce::ScopedLock guard(liveLock);
        livePanel.setSize(size_t(getParameters().size())*sizeof(float));
        auto* dst=static_cast<float*>(livePanel.getData());
        for(auto* p:getParameters())*dst++=p->getValue();
    }
    void recallProgram(int n){
        if(n==128){
            if(session.info().pc<0)return;
            const juce::ScopedLock guard(liveLock);
            if(livePanel.getSize()==size_t(getParameters().size())*sizeof(float)){
                auto* src=static_cast<const float*>(livePanel.getData());
                for(auto* p:getParameters())p->setValueNotifyingHost(*src++);
            }
            remember(-1,{});return;
        }
        if(auto xml=onward::readSlot(n)){
            if(session.info().pc<0)snapshotLive();
            if(xml->getBoolAttribute("guideRecipe")){
                for(auto* item:xml->getChildIterator()){
                    if(auto* param=state.getParameter(item->getStringAttribute("id")))
                        param->setValueNotifyingHost(param->convertTo0to1(float(item->getDoubleAttribute("value"))));
                }
            }else restoreParameters(readParameters(*xml));
            remember(n,xml->getStringAttribute("presetName"));
        }
    }
    MidiClock065 clock;
    HostTimeline hostTimeline;
    MonitorClick click;
    std::atomic<float>* clickOn=nullptr,*clickDb=nullptr;
    int64_t frames=0;
    juce::ValueTree readParameters(const juce::XmlElement& xml) const {
        auto tree=juce::ValueTree::fromXml(xml);
        auto removed=tree.getChildWithProperty("id","polarity");
        if(!removed.isValid())return tree;
        // The removed control sat immediately before rampSpeed in legacy positional snapshots.
        const size_t index=size_t(state.getParameter("rampSpeed")->getParameterIndex());
        const size_t oldCount=size_t(getParameters().size())+1;
        for(const char* key:{"hsReference","panelLiveValues"}){
            juce::MemoryBlock snapshot;
            if(!snapshot.fromBase64Encoding(tree[key].toString()))continue;
            if(snapshot.getSize()!=oldCount*sizeof(float) && snapshot.getSize()!=(oldCount-1)*sizeof(float))continue;
            snapshot.removeSection(index*sizeof(float),sizeof(float));
            tree.setProperty(key,snapshot.toBase64Encoding(),nullptr);
        }
        tree.removeChild(removed,nullptr);
        return tree;
    }
    void restoreParameters(juce::ValueTree tree,bool resumeSession=false){
        const bool oldLayout=!tree.getChildWithProperty("id","freezeOn").isValid();
        // Old PC slots and their oscillator states recall Glitch only. For the
        // unslotted live session, introduce Freeze enabled for this candidate.
        const bool introduceFreeze=resumeSession && int(tree.getProperty("hsActive",-1))<0;
        if(oldLayout){
            juce::MemoryBlock clean;
            const size_t oldCount=size_t(getParameters().size())-3-extra.size();
            if(clean.fromBase64Encoding(tree["hsReference"].toString()) && clean.getSize()==oldCount*sizeof(float)){
                const float extra[]{0.f,state.getParameter("freezeDb")->getDefaultValue()};
                clean.append(extra,sizeof(extra));tree.setProperty("hsReference",clean.toBase64Encoding(),nullptr);
            }
        }
        // Old snapshots ended at freezeDb. Append defaults in automation order
        // so an edited preset still compares with its original clean reference.
        juce::MemoryBlock reference;
        const size_t previousCount=size_t(getParameters().size())-1-extra.size();
        if(reference.fromBase64Encoding(tree["hsReference"].toString()) && reference.getSize()==previousCount*sizeof(float)){
            const size_t offset=size_t(state.getParameter("balance")->getParameterIndex())*sizeof(float);
            float oldBalance;reference.copyTo(&oldBalance,int(offset),sizeof(float));
            const float migrated=.5f+.5f*oldBalance;reference.copyFrom(&migrated,int(offset),sizeof(float));
            for(const auto& opt:onward::performance::settings){
                const float def=state.getParameter(opt.id)->getDefaultValue();reference.append(&def,sizeof def);
            }
            tree.setProperty("hsReference",reference.toBase64Encoding(),nullptr);
        }
        // 0.2.40 stored every earlier parameter in the same order and had only input 1 for MISO.
        if(reference.fromBase64Encoding(tree["hsReference"].toString()) &&
           reference.getSize()==(size_t(getParameters().size())-1)*sizeof(float)){
            const float inputOne=0.f;
            reference.append(&inputOne,sizeof(inputOne));
            tree.setProperty("hsReference",reference.toBase64Encoding(),nullptr);
        }
        auto balance=tree.getChildWithProperty("id","balance");
        if(balance.isValid()) {
            const float legacy=balance.getProperty("value");
            const float saved=float(tree.getProperty("physicalBalance",50.f+.5f*legacy));
            const bool olderVersionEdited=std::abs(std::max(0.f,2.f*saved-100.f)-legacy)>.11f;
            balance.setProperty("value",olderVersionEdited ? 50.f+.5f*legacy : saved,nullptr);
        }
        if(int(tree.getProperty("freeSizeMap",0))==0){
            const auto migrate=[](float old){return float(onward::freeSize::fromLegacyMs(old));};
            auto saved=tree.getChildWithProperty("id","timeMs");
            if(saved.isValid())saved.setProperty("value",migrate(float(saved.getProperty("value"))),nullptr);
            // A saved session may carry the clean normalized snapshot for
            // its modified-preset indicator. Migrate the same slot there.
            auto* size=state.getParameter("timeMs");
            juce::MemoryBlock reference;
            const size_t bytes=size_t(getParameters().size())*sizeof(float);
            if(reference.fromBase64Encoding(tree["hsReference"].toString()) && reference.getSize()==bytes){
                const auto offset=size_t(size->getParameterIndex())*sizeof(float);
                float before=0;
                reference.copyTo(&before,static_cast<int>(offset),sizeof(float));
                const float after=size->convertTo0to1(migrate(size->convertFrom0to1(before)));
                reference.copyFrom(&after,static_cast<int>(offset),sizeof(float));
                tree.setProperty("hsReference",reference.toBase64Encoding(),nullptr);
            }
            tree.setProperty("freeSizeMap",1,nullptr);
        }
        // APVTS otherwise retains current values for parameters absent in older files.
        auto fill=[&](const char* id,float initial){
            if(!state.getParameter(id)||tree.getChildWithProperty("id",id).isValid())return;
            juce::ValueTree param("PARAM");param.setProperty("id",id,nullptr);param.setProperty("value",initial,nullptr);
            tree.appendChild(param,nullptr);
        };
        fill("spread",0);fill("inputDb",0);fill("miso",1);fill("misoRight",0);fill("reverse",0);fill("click",0);fill("clickDb",-30);
        fill("freezeOn",introduceFreeze?1.f:0.f);fill("freezeDb",-6.f);
        for(const auto& opt:onward::performance::settings)fill(opt.id,opt.initial);
        state.replaceState(tree);
    }
    void timerCallback() override{
        const int request=requested.exchange(-1);
        if(request>=0)recallProgram(request);
        const auto batch=programQueue.read(programQueue.getNumReady());
        batch.forEach([this](int i){
            auto command=programCommands[size_t(i)];
            if(!command.save){recallProgram(command.number);return;}
            const auto name=getProgramName(command.number);
            if(session.info().pc<0)snapshotLive();
            if(onward::storeProgram(command.number,*this,name,onward::SlotWrite::selectedSlot))
                remember(command.number,name);
        });
    }
    int cc(int number,int value){
        using namespace onward::performance;
        for(size_t j=0;j<extra.size();++j)if(number==controllers[j]){
            auto* par=state.getParameter(settings[j].id);
            par->setValueNotifyingHost(settings[j].hi==1 ? float(value>0) : value/127.f);
            options[j]=extra[j]->load();
            return -1;
        }
        if(number==25) {
            const float position=value<=64 ? value/128.f : .5f+(value-64)/126.f;
            state.getParameter("balance")->setValueNotifyingHost(position);return 1;
        }
        if(number==51){state.getParameter("tempo")->setValueNotifyingHost(value>0?1.f:0.f);return 22;}
        if(number==53){auto*p=state.getParameter("timeNote");p->setValueNotifyingHost(p->convertTo0to1(float(std::clamp(value,0,8))));return 5;}
        static constexpr int ids[]={15,25,103,102,14,-1,77,-1,24,18,22,28,16,19,23,29,17,21,27,32,33,31,-1,-1,57,-1,76,72};
        static_assert(std::size(ids)==count);
        for(size_t i=0;i<count;++i){
            if(ids[i]!=number || !values[i])continue;
            size_t target=i==4&&values[22]->load()>.5f?5:i;
            const auto& s=spec[target];auto *p=state.getParameter(s.id);
            float v=value/127.f;
            if(target==0)v=value<=64?value/128.f:.5f+(value-64)/126.f;
            // At the foot of the SIZE control, CC 0 and 1 recall the same shortest bank.
            if(target==4)v=p->convertTo0to1(float(onward::freeSize::atCC(value)));
            if(target==8)v=p->convertTo0to1(mapMeasuredControl(float(value),measuredCC,sensitivityFloorDb));
            if(*s.choices && s.hi==2)v=p->convertTo0to1(float(std::clamp(value-1,0,2)));
            if(*s.choices && s.hi==1)v=value>0?1.f:0.f;
            p->setValueNotifyingHost(v);return int(target);
        }
        return -1;
    }
public:
    std::atomic<bool> altRequested{false};
    void tapTempo(){panelTap=true;}
    void rememberSaved(int n,const juce::String& name){if(session.info().pc<0)snapshotLive();remember(n,name);}
    std::atomic<bool> panelHeld{false}, grabRequested{false}, freezeHeld{false}, freezeGrab{false};
    std::atomic<float>* manual=nullptr;
    bool auditionInputsApplied=false; // Message thread only.
    std::atomic<bool> outputMuted{false}; // Monitor control, independent of stored sounds.
    std::array<bool,4> expandedSections{false,true,false,false}; // Editor visibility for this instance, on the message thread.
    std::atomic<float> receivedClockBpm{0},hostClockBpm{0};
    std::atomic<bool> receivedSongPhase{false};
    APVTS state{*this,nullptr,"OnwardGlitch",makeLayout(wrapperType!=wrapperType_Standalone)};
    PresetSession session;
    std::atomic<int> channel{0};
    OnwardProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){
        for(size_t i=0;i<count;++i)values[i]=state.getRawParameterValue(spec[i].id);
        for(size_t i=0;i<extra.size();++i)
            extra[i]=state.getRawParameterValue(onward::performance::settings[i].id);
        freezeDb=state.getRawParameterValue("freezeDb");
        manual=state.getRawParameterValue("manual");
        misoRight=state.getRawParameterValue("misoRight");
        inputDb=state.getRawParameterValue("inputDb");miso=state.getRawParameterValue("miso");
        clickOn=state.getRawParameterValue("click");clickDb=state.getRawParameterValue("clickDb");
        session.initialise(*this);channel=wrapperType==wrapperType_Standalone?onward::loadChannel():0;
        requested=0;timerCallback();startTimerHz(40);
    }
    ~OnwardProcessor() override{stopTimer();}
    void remember(int n,juce::String name){current=std::max(0,n);session.remember(n,name);updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));}
    juce::String const getName() const override{return "Onward Glitch + Freeze";}
    bool acceptsMidi()const override{return true;}bool producesMidi()const override{return false;}bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return 120.;}
    int getNumPrograms()override{return 128;}int getCurrentProgram()override{return current.load();}
    void setCurrentProgram(int n)override{if(n>=0&&n<128)requested=n;}
    const juce::String getProgramName(int n)override{return onward::programLabel(n);}
    void changeProgramName(int,const juce::String&)override{}
    bool isBusesLayoutSupported(const BusesLayout& l)const override{return (l.getMainInputChannelSet()==juce::AudioChannelSet::mono()||l.getMainInputChannelSet()==juce::AudioChannelSet::stereo())&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
    void updateInputRouting() {
        const bool mono=miso->load()>.5f;
        const bool second=misoRight->load()>.5f;
        monoFromLeft.setTargetValue(mono && !second ? 1.f : 0.f);
        monoFromRight.setTargetValue(mono && second ? 1.f : 0.f);
    }
    void prepareToPlay(double rate,int)override{
        core=std::make_unique<Engine>(float(rate));
        freezeCore=std::make_unique<onward::freeze::Engine>(rate);
        ducking={};for(auto& envelope:ducking)envelope.prepare(rate);modulation={};release[0]={};release[1]={};lastTap=-1;
        padBalance.reset(rate,.020);padBalance.setCurrentAndTargetValue(std::min(1.f,values[1]->load()*.02f));
        freezeTrim.reset(rate,.008);
        freezeTrim.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(freezeDb->load()));
        rightCore=getTotalNumInputChannels()>1?std::make_unique<Engine>(float(rate)):nullptr;
        muteGain.reset(rate,.008);muteGain.setCurrentAndTargetValue(outputMuted.load()?0.f:1.f);
        inputGain.reset(rate,.008);postGain.reset(rate,.008);monoFromLeft.reset(rate,.012);monoFromRight.reset(rate,.012);
        inputGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inputDb->load()));
        postGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(std::max(0.f,values[25]->load())));
        updateInputRouting();
        monoFromLeft.setCurrentAndTargetValue(monoFromLeft.getTargetValue());
        monoFromRight.setCurrentAndTargetValue(monoFromRight.getTargetValue());
        clock.reset(rate);click.reset(rate);frames=0;hostTimeline={};hostClockBpm=0.f;
    }
    void releaseResources()override{core.reset();rightCore.reset();freezeCore.reset();}
    onward::freeze::Controls freezeControls(float bpm) const {
        const auto& p=effective;
        onward::freeze::Controls c;
        c.enabled=p[3]>.5f; c.manual=manual->load()>.5f; c.held=freezeHeld.load();
        const bool shape=p[19]>=.5f, effects=p[20]>=.5f, errors=p[21]>=.5f;
        c.octave=effects ? (p[12]<=64 ? p[12]/128.f : .5f+(p[12]-64)/126.f) : .5f;
        c.error=errors ? p[16]/127.f : 0.f;
        c.spread=p[27]>=.5f;
        c.cleanGlitchClock=c.error==0.f && p[6]<.5f;
        const float lowTexture=effects ? std::clamp(p[13]/57.f,0.f,1.f) : 1.f;
        c.textureRate=.1f+.9f*(lowTexture*lowTexture);
        c.drive=effects ? std::clamp((p[13]-71.f)/56.f,0.f,1.f) : 0.f;
        c.effectsAssigned=effects;
        c.animate=effects ? int(p[14]) : 1;
        c.eq=effects ? (p[15]<=64.f?p[15]/128.f:.5f+(p[15]-64.f)/126.f) : .5f;
        const float blend=p[18]/127.f;
        const float conditionRoute=p[17]==1 ? 1.f : blend;
        c.timingChance=c.error*(p[17]==0 ? 1.f : blend);
        c.rateChance=std::clamp(1.5f*c.error-.5f,0.f,1.f)*conditionRoute;
        c.speedChance=c.error*c.error*(p[17]==2 ? 1.f : blend);
        c.condition=.9f*(2*c.error-c.error*c.error)*(p[17]==1 ? 1.f : blend);
        float sensitivity=1.f-mapMeasuredControl(-p[8],{12,40,42,44,60},measuredCC)/127.f;
        c.triggerMultiplier=1.f+1.25f*(sensitivity+sensitivity*sensitivity);
        const double lengthMs=p[22]>.5f ? 60000./std::max(20.f,bpm)*core->clocksPerSlice()/24. : p[4];
        c.period=std::clamp(int(std::lround(lengthMs*31.25)),1000,32766);
        const int cycles=int(16*p[9]/127.f+2);
        c.sustainCycles=shape && cycles<=16 ? cycles : 10000;
        if(shape && p[10]==0) c.fadeStep=1.f/(8*c.period);
        if(shape && p[10]==1) {
            constexpr float periods[]{8,7,6,5,4,3,2,1,.5f};
            const int index=std::clamp(int(8*p[11]/127.f),0,8);
            c.fadeStep=std::min(.005f,1.f/(c.period*periods[index]));
        }
        return c;
    }
    void processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi)override{
        juce::ScopedNoDenormals quiet;
        if(!core||b.getNumChannels()<2){b.clear();return;}
        using namespace onward::performance;
        for(size_t i=0;i<count;++i)physical[i]=values[i] ? values[i]->load() : spec[i].initial;
        for(size_t i=0;i<extra.size();++i)options[i]=extra[i]->load();
        auto updateKnobs=[&](double elapsed) {
            effective=physical;modulation.apply(effective,options,elapsed);
            core->params=effective;core->params[3]=0;
            core->params[25]=std::min(core->params[25],0.f);
            if(effective[19]==2){core->params[9]=127;core->params[10]=2;}
            if(effective[20]==2){core->params[12]=64;core->params[13]=64;core->params[14]=1;core->params[15]=64;}
            if(effective[21]==2)core->params[16]=0;
            if(rightCore)rightCore->params=core->params;
            padBalance.setTargetValue(std::min(1.f,effective[1]*.02f));
        };
        updateKnobs(0.);
        juce::Optional<juce::AudioPlayHead::PositionInfo> pos;
        const bool hosted=wrapperType!=wrapperType_Standalone;
        if(hosted)if(auto* h=getPlayHead())pos=h->getPosition();
        const double reported=pos && pos->getBpm() ? *pos->getBpm() : 0.;
        const bool hostTempo=reported>0. && std::isfinite(reported);
        float localTempo=hostTempo ? float(std::clamp(reported,20.,300.)) : core->params[23];
        hostClockBpm.store(hostTempo ? localTempo : 0.f,std::memory_order_relaxed);
        if(hosted)hostTimeline.begin(pos ? &*pos : nullptr,getSampleRate(),localTempo,b.getNumSamples());
        click.begin(pos?&*pos:nullptr,clickOn && clickOn->load()>.5f,clickDb?clickDb->load():-30.f);
        float *left=b.getWritePointer(0),*right=b.getWritePointer(1);
        inputGain.setTargetValue(juce::Decibels::decibelsToGain(inputDb->load()));
        postGain.setTargetValue(juce::Decibels::decibelsToGain(std::max(0.f,physical[25])));
        // The additional six dB sit after the P5.4 output bounds.
        core->params[25]=std::min(core->params[25],0.f);
        muteGain.setTargetValue(outputMuted.load(std::memory_order_relaxed)?0.f:1.f);
        updateInputRouting();
        if(rightCore){rightCore->params=core->params;rightCore->tempoBpm=core->tempoBpm;}
        auto applyControl=[&](int cc,int value){
            core->glitchControl(cc,value);
            if(rightCore)rightCore->glitchControl(cc,value);
        };
        if(core->glitchHeld!=panelHeld.load())applyControl(105,panelHeld.load());
        if(core->manualGlitch!=(manual->load()>.5f))applyControl(78,int(manual->load()>.5f));
        if(grabRequested.exchange(false))applyControl(108,127);
        auto tap=[&](int64_t sample){
            if(lastTap>=0 && sample>lastTap){
                const double bpm=60.*getSampleRate()/double(sample-lastTap);
                if(bpm>=20 && bpm<=300){
                    auto* par=state.getParameter("bpm");par->setValueNotifyingHost(par->convertTo0to1(float(bpm)));
                    physical[23]=float(bpm);
                    if(!hostTempo)localTempo=physical[23];
                    state.getParameter("tempo")->setValueNotifyingHost(1);physical[22]=1;
                    updateKnobs(0.);
                }
            }
            lastTap=sample;
        };
        if(panelTap.exchange(false))tap(frames);
        auto fc=freezeControls(clock.bpm(frames)>0 ? clock.bpm(frames) : localTempo);
        auto setFreezeBypass=[&]{core->companionFreezeOn=fc.enabled;if(rightCore)rightCore->companionFreezeOn=fc.enabled;};
        setFreezeBypass();
        if(freezeGrab.exchange(false) && fc.enabled) freezeCore->grab=true;
        const float freezeMaster=juce::Decibels::decibelsToGain(core->params[25]);
        freezeTrim.setTargetValue(juce::Decibels::decibelsToGain(freezeDb->load()));
        auto nextMidi=midi.cbegin();
        int clocksPerSlice=core->clocksPerSlice();
        for(int i=0;i<b.getNumSamples();++i){
            while(nextMidi!=midi.cend() && (*nextMidi).samplePosition<=i) {
                const auto m=(*nextMidi).getMessage();
                const bool accepted=channel.load()==0 || channel.load()==m.getChannel();
                if(accepted && m.isProgramChange()){
                    const int n=m.getProgramChangeNumber();postProgram(n==0?128:n,false);
                }
                if(accepted && m.isController()) {
                    const int number=m.getControllerNumber(), value=m.getControllerValue();
                    if(number==111 && value>=1 && value<=122)postProgram(value,true);
                    if(number==93 || number==107)tap(frames+i);
                    if(number==104)altRequested.store(value>0);
                    if(number==71) {
                        state.getParameter("miso")->setValueNotifyingHost(value>0?1.f:0.f);
                        updateInputRouting();
                    } else {
                        const int index=cc(number,value);
                        if(index>=0)physical[index]=values[index]->load();
                    }
                    updateKnobs(0.);clocksPerSlice=core->clocksPerSlice();
                    applyControl(number,value);
                    if(number==105)panelHeld.store(value>0);
                    if(number==78)state.getParameter("manual")->setValueNotifyingHost(value>0?1.f:0.f);
                    if(number==106)freezeHeld.store(value>0);
                    if(number==109 && values[3]->load()>.5f)freezeCore->grab=true;
                    if(number==102 && !value)freezeHeld=false;
                    if(number==103 && !value){panelHeld=false;applyControl(105,0);}
                    fc=freezeControls(core->tempoBpm);
                    setFreezeBypass();
                }
                if(m.isMidiClock())clock.tick(frames+i,core->localQuarter);
                else if(m.isMidiStart())clock.start();
                else if(m.isMidiStop())clock.stop();
                else if(m.isMidiContinue())clock.resume();
                else if(m.isSongPositionPointer())clock.locate(m.getSongPositionPointerMidiBeat());
                ++nextMidi;
            }
            const int64_t frame=frames+i;
            if((frame&31)==0 && hasTargets(options)){
                updateKnobs(32./getSampleRate());clocksPerSlice=core->clocksPerSlice();
                fc=freezeControls(core->tempoBpm);
            }
            const float externalTempo=clock.bpm(frame);
            core->tempoBpm=std::clamp(externalTempo>0 ? externalTempo : localTempo,20.f,300.f);
            core->midiClockRevision=clock.phaseRevision();
            core->midiTransportRevision=clock.transportRevision();
            core->midiQuarter=clock.quarterPosition(frame,core->tempoBpm);
            if(hosted)hostTimeline.resolve(i,core->midiQuarter,core->midiClockRevision,core->midiTransportRevision);
            core->midiSlicePhase=clock.divisionPhaseFromQuarter(core->midiQuarter,clocksPerSlice);
            if(rightCore) {
                rightCore->tempoBpm=core->tempoBpm;
                rightCore->midiQuarter=core->midiQuarter;
                rightCore->midiSlicePhase=core->midiSlicePhase;
                rightCore->midiClockRevision=core->midiClockRevision;
                rightCore->midiTransportRevision=core->midiTransportRevision;
            }
            const float in=inputGain.getNextValue(),out=postGain.getNextValue();
            const float fromLeft=rightCore ? monoFromLeft.getNextValue() : 1.f;
            const float fromRight=rightCore ? monoFromRight.getNextValue() : 0.f;
            const float freezeLeft=left[i]*in;
            const float freezeRight=rightCore ? right[i]*in : freezeLeft;
            const float decay=1.f/std::max(1.f,float(getSampleRate()*fc.period/onward::freeze::internalRate));
            const float gTail=release[0].tick(effective[2]>.5f,options[trails],decay);
            const float fTail=release[1].tick(effective[3]>.5f,options[trails],decay);
            const bool trailingG=effective[2]<.5f && gTail>0;
            const bool trailingF=effective[3]<.5f && fTail>0;
            core->releasingGlitch=trailingG;
            core->params[2]=trailingG ? 1.f : effective[2];
            core->companionFreezeOn=effective[3]>.5f;
            const bool glock=panelHeld.load() || trailingG;
            if(core->glitchHeld!=glock)applyControl(105,glock);
            const float routedRight=freezeRight+fromLeft*(freezeLeft-freezeRight);
            const float routedLeft=fromRight==1.f ? freezeRight : freezeLeft+fromRight*(freezeRight-freezeLeft);
            for(int ear=0;ear<2;++ear){
                ducking[ear].advance(ear ? routedRight : routedLeft,options[depth]/127.f,options[duck]);
                core->performanceWetGain[ear]=ducking[ear].gain*(options[trails] ? gTail : 1.f);
            }
            if(rightCore){rightCore->releasingGlitch=trailingG;rightCore->params[2]=core->params[2];rightCore->performanceWetGain=core->performanceWetGain;}
            auto voice=fc;
            if(trailingF){voice.enabled=true;voice.held=true;voice.manual=true;}
            const auto& leftCycle=rightCore && fromRight==1.f ? rightCore->cycle : core->cycle;
            const auto& rightCycle=rightCore && fromLeft==0.f ? rightCore->cycle : core->cycle;
            const auto leftBefore=leftCycle.cycleNumber, rightBefore=rightCycle.cycleNumber;
            const auto y=core->process(freezeLeft);
            const auto second=rightCore ? rightCore->process(freezeRight) : y;
            float l=y[0],r=y[1];
            if(fromRight==1.f)l=second[0];
            else if(fromRight>0.f)l+=fromRight*(second[0]-l);
            if(fromLeft==0.f)r=second[1];
            else if(fromLeft<1.f)r=second[1]+fromLeft*(r-second[1]);
            freezeCore->sidechain.queue(leftCycle.cycleNumber!=leftBefore,
                                        rightCycle.cycleNumber!=rightBefore);
            voice.sidePeriod={leftCycle.period*freezeCore->ratio,rightCycle.period*freezeCore->ratio};
            voice.sideDepth=options[sidechain] ? ducking[0].amount : 0.f;
            const auto pad=freezeCore->process({routedLeft,routedRight},voice);
            const float tick=click.sample(i),monitor=muteGain.getNextValue();
            const float padGain=freezeTrim.getNextValue()*freezeMaster*core->s_dryWetL_2*padBalance.getNextValue()*(trailingF ? fTail : 1.f);
            const float padLeft=padGain*pad[0]*ducking[0].gain;
            const float padRight=padGain*pad[1]*ducking[1].gain;
            left[i]=monitor*(out*(l+padLeft)+tick);
            right[i]=monitor*(out*(r+padRight)+tick);
            if(pad[0]!=0.f)left[i]=std::clamp(left[i],-1.f,1.f);
            if(pad[1]!=0.f)right[i]=std::clamp(right[i],-1.f,1.f);
        }
        receivedClockBpm.store(clock.bpm(frames+b.getNumSamples()-1),std::memory_order_relaxed);
        midi.clear();
        receivedSongPhase.store(clock.hasSongPhase(),std::memory_order_relaxed);
        frames+=b.getNumSamples();
    }
    void getStateInformation(juce::MemoryBlock& b)override{
        auto t=state.copyState();
        auto balance=t.getChildWithProperty("id","balance");
        const float physicalValue=balance.getProperty("value");
        t.setProperty("physicalBalance",physicalValue,nullptr);
        balance.setProperty("value",std::max(0.f,2.f*physicalValue-100.f),nullptr);
        t.setProperty("freeSizeMap",1,nullptr);session.serialize(t);
        const juce::ScopedLock guard(liveLock);
        if(session.info().pc>=0 && !livePanel.isEmpty())t.setProperty("panelLiveValues",livePanel.toBase64Encoding(),nullptr);
        else t.removeProperty("panelLiveValues",nullptr);
        if(wrapperType!=wrapperType_Standalone)t.setProperty("inputChannel",channel.load(),nullptr);
        if(auto x=t.createXml())copyXmlToBinary(*x,b);
    }
    void setStateInformation(const void*data,int bytes)override{
        auto x=getXmlFromBinary(data,bytes);if(!x||!x->hasTagName("OnwardGlitch"))return;
        requested=-1;if(wrapperType!=wrapperType_Standalone)channel=std::clamp(x->getIntAttribute("inputChannel",0),0,16);
        auto tree=readParameters(*x);
        {
            const juce::ScopedLock guard(liveLock);
            livePanel.reset();livePanel.fromBase64Encoding(tree["panelLiveValues"].toString());
            if(livePanel.getSize()==(size_t(getParameters().size())-1)*sizeof(float)){
                const float inputOne=0.f;
                livePanel.append(&inputOne,sizeof(inputOne));
            }
        }
        tree.removeProperty("panelLiveValues",nullptr);
        restoreParameters(tree,true);int n=std::clamp(x->getIntAttribute("hsActive",-1),-1,127);
        current=std::max(0,n);session.remember(n,x->getStringAttribute("hsName"),tree["hsReference"].toString());
    }
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
};

#include "PanelHelp.hpp"
struct DialCell:juce::Component{
    juce::Label title,detail;
    juce::Slider dial;
    juce::ComboBox menu;
    juce::TextButton toggle;
    std::unique_ptr<APVTS::ButtonAttachment> toggleBinding;
    std::vector<std::unique_ptr<juce::TextButton>> segments;
    std::unique_ptr<APVTS::SliderAttachment> sliderBinding;
    std::unique_ptr<APVTS::ComboBoxAttachment> menuBinding;
    std::unique_ptr<juce::ParameterAttachment> segmentBinding;
    DialCell(APVTS& state,size_t i)
        : DialCell(state,i<count ? spec[i] : onward::performance::settings[i-count],i) {}
    DialCell(APVTS&s,const ParamSpec& p,size_t i=std::size_t(-1)){
        setComponentID(p.id);
        title.setText(p.label,juce::dontSendNotification);title.setFont(juce::FontOptions(12,juce::Font::bold));
        title.setColour(juce::Label::textColourId,moss);addAndMakeVisible(title);
        detail.setFont(juce::FontOptions(11));detail.setColour(juce::Label::textColourId,moss);
        detail.setJustificationType(juce::Justification::centredRight);addAndMakeVisible(detail);
        if(*p.choices && p.hi==1 && i!=22){
            title.setVisible(false);toggle.setButtonText(p.label);toggle.setTitle(p.label);
            toggle.getProperties().set("chip",true);
            toggle.setClickingTogglesState(true);addAndMakeVisible(toggle);
            toggleBinding=std::make_unique<APVTS::ButtonAttachment>(s,p.id,toggle);
        }else if(*p.choices && i!=5){
            auto options=juce::StringArray::fromTokens(p.choices,"|","");
            for(int k=0;k<options.size();++k){
                auto button=std::make_unique<juce::TextButton>(options[k]);
                button->setConnectedEdges((k?juce::Button::ConnectedOnLeft:0)|(k+1<options.size()?juce::Button::ConnectedOnRight:0));
                button->setTitle(juce::String(p.label)+" "+options[k]);
                button->onClick=[this,k]{segmentBinding->setValueAsCompleteGesture(float(k));};
                addAndMakeVisible(*button);segments.push_back(std::move(button));
            }
            segmentBinding=std::make_unique<juce::ParameterAttachment>(*s.getParameter(p.id),[this](float value){
                for(size_t k=0;k<segments.size();++k)segments[k]->setToggleState(int(k)==juce::roundToInt(value),juce::dontSendNotification);
            },nullptr);
            segmentBinding->sendInitialUpdate();
        }else if(*p.choices){
            menu.addItemList(juce::StringArray::fromTokens(p.choices,"|",""),1);
            addAndMakeVisible(menu);menuBinding=std::make_unique<APVTS::ComboBoxAttachment>(s,p.id,menu);
        }else{
            dial.setSliderStyle(juce::Slider::LinearHorizontal);dial.setTextBoxStyle(juce::Slider::TextBoxRight,false,60,23);
            dial.setColour(juce::Slider::thumbColourId,moss);dial.setColour(juce::Slider::trackColourId,amber);
            dial.setColour(juce::Slider::backgroundColourId,moss.withAlpha(.17f));dial.setColour(juce::Slider::textBoxTextColourId,ink);
            dial.setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
            addAndMakeVisible(dial);sliderBinding=std::make_unique<APVTS::SliderAttachment>(s,p.id,dial);
            if(bipolar(p.id)){
                configureBipolarSlider(dial);
                auto describe=[this,i]{
                    float raw=float(dial.getValue());bool low=raw<64;
                    juce::String text;
                    if(i==12)text=raw==64?"Unison":low?"Lower octave":"Upper octave";
                    if(i==13)text=raw==64?"Clean":low?"Rate reduce":"Drive";
                    if(i==15){
                        if(raw==64)text="Flat";else{
                            int index=std::clamp(juce::roundToInt(raw),0,127);
                            float hz=low?Engine::table_gEqLowFreq[index]:Engine::table_gEqHighFreq[index];
                            text=juce::String(low?"LP  ":"HP  ")+juce::String(juce::roundToInt(hz))+" Hz";
                        }
                    }
                    detail.setText(text,juce::dontSendNotification);
                };
                dial.onValueChange=describe;describe();
            }
        }
        const auto help=onwardPanelHelp(p.id);
        title.setTooltip(help);detail.setTooltip(help);dial.setTooltip(help);
        for(auto* child:dial.getChildren())
            if(auto* valueBox=dynamic_cast<juce::Label*>(child))valueBox->setTooltip(help);
        toggle.setTooltip(help);menu.setTooltip(help);
        for(auto& button:segments)button->setTooltip(help);
    }
    void resized()override{
        auto r=getLocalBounds();auto top=r.removeFromTop(18);title.setBounds(top);detail.setBounds(top);
        toggle.setBounds(getLocalBounds());menu.setBounds(r.reduced(3,1));dial.setBounds(r);
        int n=int(segments.size());auto strip=r.reduced(3,1);
        for(int k=0;k<n;++k){
            int x=strip.getX()+strip.getWidth()*k/n;
            segments[k]->setBounds(x,strip.getY(),strip.getX()+strip.getWidth()*(k+1)/n-x,strip.getHeight());
        }
    }
};
#include "PedalPanel.hpp"
juce::AudioProcessorEditor* OnwardProcessor::createEditor(){
    // A one-shot audition option on the Standalone. Presets remain selectable
    // and the two pedal switches still work normally after the window opens.
    static bool usedAuditionOption=false;
    if (!usedAuditionOption && wrapperType==wrapperType_Standalone &&
        juce::JUCEApplicationBase::getCommandLineParameterArray().contains("--freeze-solo")) {
        usedAuditionOption=true;
        state.getParameter("glitchOn")->setValueNotifyingHost(0.f);
        state.getParameter("freezeOn")->setValueNotifyingHost(1.f);
        if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains("--error-zero"))
            state.getParameter("error")->setValueNotifyingHost(0.f);
        std::fprintf(stderr,"Freeze solo: Glitch %.0f, Freeze %.0f\n",
                     double(state.getRawParameterValue("glitchOn")->load()),
                     double(state.getRawParameterValue("freezeOn")->load()));
    }
    if(!usedAuditionOption && wrapperType==wrapperType_Standalone &&
       juce::JUCEApplicationBase::getCommandLineParameterArray().contains("--dual")){
        usedAuditionOption=true;
        for(auto id:{"glitchOn","freezeOn"})state.getParameter(id)->setValueNotifyingHost(1.f);
        state.getParameter("manual")->setValueNotifyingHost(0.f);
    }
    return new Panel(*this);
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new OnwardProcessor;}
