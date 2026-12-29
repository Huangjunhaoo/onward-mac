    std::unique_ptr<study::Instrument> instrument;
    study::Panel live;
    HostTimeline timeline;
    MonitorClick click;
    bool hostDriven=false;
    MidiClock065 clock;
    int64_t frames=0,lastTap=-1;
    // Audio thread only. A validated full restore starts a new tap pair.
    // Keep the clock receiver and already submitted DSP events intact.
    unsigned tapVersion=0,grabVersion=0,queuedG=0,queuedF=0;
    void collectGrabs(bool empty) noexcept {
        const auto generation=restoredPanel.load();
        if(generation!=grabVersion){
            queuedG=queuedF=0;
            grabVersion=generation;
        }
        if(grabRequested.exchange(false))queuedG=study::Producer::add(queuedG,1);
        if(freezeGrab.exchange(false))queuedF=study::Producer::add(queuedF,1);
        if(empty)return;
        if((queuedG||queuedF) && pairEnabled() && checkTiming()){
            if(queuedG)midiGrab(false);
            if(queuedF)midiGrab(true);
            queuedG=queuedF=0;
            return;
        }
        if(queuedG)instrument->trigger(false,queuedG);
        if(queuedF)instrument->trigger(true,queuedF);
        queuedG=queuedF=0;
    }

    std::atomic<int> requested{-1};
    // A delayed disk acknowledgement must never detach the Live return
    // point of a newer program. A fresh tag also covers reselecting a slot.
    using Selection = std::uint64_t;
    static_assert(std::atomic<Selection>::is_always_lock_free);
    std::atomic<Selection> selection{256},nextTag{1};
    Selection choice(int pc,int pedal) noexcept {
        return (nextTag.fetch_add(1,std::memory_order_relaxed)<<16)
             | (Selection(pedal+1)<<8) | Selection(std::max(pc,0));
    }
    static int pedalOf(Selection v) noexcept {return int((v>>8)&255u)-1;}
    std::atomic<bool> panelTap{false};
    std::atomic<unsigned> restoredPanel{0};
    std::atomic<bool> prepared{false};
    std::atomic<bool> resetPending{false};
    static_assert(std::atomic<bool>::is_always_lock_free);
    // The panel edits the next frame. Keep last-rendered sample telemetry
    // independent of control-only callbacks and paused panel editing.
    std::atomic<float> panelReceiver{0.f};
    void finishPanelClock() noexcept {
        panelReceiver.store(clock.bpm(frames),std::memory_order_relaxed);
    }
    std::atomic<unsigned> processedBlocks{0};
    unsigned seenBlocks=0; // timer thread only
    double lastActivity=0;
    std::atomic<unsigned> replacing{0},revisions{0};
    struct Restore {
        OnwardProcessor& p;
        explicit Restore(OnwardProcessor& owner) noexcept:p(owner){++p.replacing;}
        ~Restore(){p.saveComplete();++p.revisions;--p.replacing;}
        Restore(const Restore&)=delete;
        Restore& operator=(const Restore&)=delete;
    };
    enum Extra {manualIndex=count+onward::performance::settingCount, monoIndex, expIndex, polarityIndex, gHoldIndex, fHoldIndex, clockIndex, inputIndex, trimIndex, secondIndex, total};
    SavedGrid grid;
    void archivePoint(size_t j,float value) noexcept{
        if(j<count)grid.saved[j]=value;
        else if(j==inputIndex)grid.saved[count]=value;
        else if(j==trimIndex)grid.saved[count+1]=value;
    }
    // A writer only publishes its boundaries. Storage and retries belong
    // to the non-realtime reader. A second writer may overlap a reset.
    std::atomic<unsigned> changesInFlight{0}, completedChanges{0};
    struct Change {
        OnwardProcessor& owner;
        explicit Change(OnwardProcessor& p) noexcept:owner(p){++owner.changesInFlight;}
        ~Change(){++owner.completedChanges;--owner.changesInFlight;}
        Change(const Change&)=delete;
        Change& operator=(const Change&)=delete;
    };
    struct Local {
        juce::RangedAudioParameter* ui=nullptr;
        std::atomic<float>* raw=nullptr;
        std::atomic<float> pending{-999.f};
        float load()const {
            const auto p=pending.load();
            if(p!=-999.f)return p;
            if(raw)return raw->load();
            if(ui)return ui->convertFrom0to1(ui->getValue());
            return 0.f;
        }
        float fromFile(float x)const noexcept {
            const auto& r=ui->getNormalisableRange();
            if(r.interval>0.f && r.interval<1.f)return SavedGrid::snap(r.start,r.end,r.interval,x,x);
            return ui->convertFrom0to1(ui->convertTo0to1(x));
        }
        inline static thread_local const Local* publishing=nullptr;
        void commit(){
            const float v=pending.load();if(v==-999.f||!ui)return;
            const juce::ScopedValueSetter<const Local*> self(publishing,this);
            ui->setValueNotifyingHost(ui->convertTo0to1(v));
            float expected=v;pending.compare_exchange_strong(expected,-999.f);
        }
    };
    std::array<Local,total> local;
    // Processor listeners see the new value after the parameter attachments.
    // Ignore our own timer publication. A subsequent direct edit supersedes
    // the older controller value awaiting that timer, on this parameter only.
    struct Edited final : juce::AudioProcessorListener {
        std::array<Local*,total> byIndex{};
        OnwardProcessor& owner;
        explicit Edited(OnwardProcessor& p):owner(p){}
        void audioProcessorParameterChanged(juce::AudioProcessor*,int i,float) override {
            if(unsigned(i)>=byIndex.size() || owner.replacing.load())return;
            auto* item=byIndex[size_t(i)];
            if(item && item!=Local::publishing)item->pending=-999.f;
        }
        void audioProcessorChanged(juce::AudioProcessor*,const juce::AudioProcessorListener::ChangeDetails&)override{}
    } edited{*this};
public:
    // Message thread only. Read the effective switch state before deciding
    // which action a press or release represents.
    void publishControls(){
        if(replacing.load() || (programSerial.load()&1u) || changesInFlight.load())return;
        for(auto& v:local)v.commit();
    }
private:
#include "StudyState.inc"
#include "PedalWrites.inc"
#include "ProgramCache.inc"
    // Single audio consumer. The producer publishes an entire control set
    // before dropping the restore guard. An overlapping first block has no
    // previous processed state yet, so it can use that completed restore.
    struct Complete {
        std::array<float,total> values{};
        unsigned revision=0, program=0;
    };
    std::array<Complete,3> completedPanel{};
    std::atomic<unsigned> exchangeSlot{1};
    std::atomic_flag staging=ATOMIC_FLAG_INIT;
    unsigned publishSlot=0; // guarded by staging, producer only
    unsigned consumeSlot=2, heardRevision=0; // consumer only
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    void saveComplete() noexcept {
        if(staging.test_and_set())return;
        const unsigned change=completedChanges.load(),serial=programSerial.load(),rev=revisions.load();
        if(replacing.load()==1 && !changesInFlight.load() && !(serial&1u)){
            auto& dst=completedPanel[publishSlot];
            for(size_t i=0;i<total;++i)dst.values[i]=local[i].load();
            if(replacing.load()==1 && !changesInFlight.load() && completedChanges.load()==change &&
               programSerial.load()==serial && revisions.load()==rev){
                dst.revision=rev+1;dst.program=serial;
                publishSlot=exchangeSlot.exchange(publishSlot|4u)&3u;
            }
        }
        staging.clear();
    }
    template<class Reader> void decodeLive(Reader get) noexcept {
        for(size_t i=0;i<count;++i)live.knobs[i]=local[i].ui?get(i):spec[i].initial;
        for(size_t j=0;j<live.options.size();++j)live.options[j]=get(count+j);
        live.holdG=get(gHoldIndex)>.5f&&live.knobs[2]>.5f;
        live.holdF=get(fHoldIndex)>.5f&&live.knobs[3]>.5f;
        live.mixCommand=mixCommand;live.calibrateMix=mc6Timing.load();
        live.manual=get(manualIndex)>.5f;
        live.miso=get(monoIndex)>.5f;live.second=get(secondIndex)>.5f;
        live.cablePair=misoPair.load() && getTotalNumInputChannels()==2;
        live.muted=outputMuted.load();
        live.input=juce::Decibels::decibelsToGain(get(inputIndex));
        live.output=juce::Decibels::decibelsToGain(live.knobs[25]);
        live.freezeTrim=juce::Decibels::decibelsToGain(get(trimIndex));
        live.expression=int(get(expIndex));live.reverseExpression=get(polarityIndex)>.5f;
        live.receivedBpm=get(clockIndex)>.5f?clock.bpm(frames):0.f;
        if(live.receivedBpm>0)live.knobs[22]=1;
        hostDriven=false;
        if(live.knobs[22]>.5f && live.receivedBpm<=0 && hostClockBpm.load()>0){
            live.knobs[23]=hostClockBpm.load();
            if(timeline.playing){
                hostDriven=true;
                live.receivedBpm=live.knobs[23];
            }
        }
    }
    void useComplete(bool preview) noexcept {
        if(exchangeSlot.load()&4u)consumeSlot=exchangeSlot.exchange(consumeSlot)&3u;
        const auto& saved=completedPanel[consumeSlot];
        const unsigned rev=revisions.load();
        if(saved.revision!=heardRevision && (saved.revision==rev || saved.revision==rev+1u) &&
           saved.program==programSerial.load()){
            decodeLive([&saved](size_t j){return saved.values[j];});
            heardRevision=saved.revision;
        }
        if(!preview)instrument->set(live);
    }
    void readPanel(bool preview=false){
        // One bounded read. During a state replacement, keep the last
        // coherent panel without stalling the callback or the sample clock.
        const auto revision=revisions.load();
        const auto serial=programSerial.load();
        auto previous=live;const bool previousHost=hostDriven;
        if((serial&1u)||replacing.load()){
            useComplete(preview);
            return;
        }
        decodeLive([this](size_t j){return local[j].load();});
        if(replacing.load()||revisions.load()!=revision||programSerial.load()!=serial){
            live=previous;hostDriven=previousHost;
            useComplete(preview);
            return;
        }
        heardRevision=revision;
        if(preview)return;
        if(live.knobs[2]<.5f&&local[gHoldIndex].load()>.5f)local[gHoldIndex].pending=0;
        if(live.knobs[3]<.5f&&local[fHoldIndex].load()>.5f)local[fHoldIndex].pending=0;
        receivedClockBpm=live.receivedBpm;
        receivedSongPhase=live.receivedBpm>0&&clock.hasSongPhase();
        instrument->set(live);
    }
    void tap(){
        const auto version=restoredPanel.load();
        if(tapVersion!=version){lastTap=-1;tapVersion=version;}
        if(lastTap>=0&&frames>lastTap){
            const double bpm=60.*getSampleRate()/double(frames-lastTap);
            if(bpm>=20&&bpm<=300){
                // Use the same tenths as the running local 24 PPQN clock.
                // A timer flush must not choose a second saved tempo.
                const auto tenths=(600ll*static_cast<long long>(getSampleRate())+(frames-lastTap)/2)/(frames-lastTap);
                const float value=spec[23].lo+float(tenths-std::lround(spec[23].lo*10.f))*spec[23].step;
                archivePoint(23,value);
                local[23].pending=value;local[22].pending=1;instrument->anchorTap();
            }
        }
        lastTap=frames;
    }
    // Relative MIDI capture position observed with the MC6 and the 828.
    // Manual panel presses join the MIDI queue only in the calibrated
    // dual setting. Automatic input detection never enters the queue.
    struct TimedGrabs {
        static constexpr int delayMs=28;
        static constexpr unsigned capacity=(96000*45+999)/1000+1;
        struct Slot {int64_t due; unsigned count;};
        std::array<Slot,capacity> items{};
        unsigned head=0,used=0;
        void clear() noexcept {head=used=0;}
        bool push(int64_t when) noexcept {
            if(used){
                auto& last=items[(head+used-1)%capacity];
                when=std::max(when,last.due);
                if(last.due==when){last.count=study::Producer::add(last.count,1);return true;}
            }
            // At most one slot per frame within the 45 ms bound, including
            // simultaneous arrival and delivery at the same frame.
            if(used==capacity)return false;
            items[(head+used)%capacity]={when,1};++used;return true;
        }
        unsigned pop(int64_t now) noexcept {
            if(!used || items[head].due>now)return 0;
            auto count=items[head].count;head=(head+1)%capacity;--used;return count;
        }
    };
    std::array<TimedGrabs,2> deferred;
    uint64_t mixCommand=0;
    onward::bench::PairClock pairClock;
    int grabWait=0, grabHz=0;
    unsigned timingProgram=0,timingRestore=0;
    void clearTimed() noexcept {
        pairClock.reset();
        for(auto& q:deferred)q.clear();
        timingProgram=programSerial.load();timingRestore=restoredPanel.load();
    }
    bool checkTiming() noexcept {
        if(!mc6Timing.load()){
            if(pairClock.engaged()||deferred[0].used||deferred[1].used)clearTimed();
            return false;
        }
        if(programSerial.load()!=timingProgram || restoredPanel.load()!=timingRestore)clearTimed();
        return true;
    }
    bool glitchWriting() const noexcept {
        auto& s=instrument->state();
        const auto a=onward::glitchCapture.activity;
        return s.get(a)||s.get(a+4u);
    }
    bool freezeWriting() const noexcept {
        auto& s=instrument->state();
        const auto a=onward::freezeCapture.activity;
        return s.get(a)||s.get(a+4u);
    }
    bool pairEnabled() const noexcept {
        return grabHz==48000 && dualSettings();
    }
    bool dualSettings() const noexcept {
        return mc6Cadence.load() && mc6Timing.load() &&
               local[2].load()>.5f && local[3].load()>.5f && local[manualIndex].load()>.5f &&
               local[22].load()<.5f && local[clockIndex].load()<.5f &&
               std::abs(local[4].load()-float(onward::freeSize::atCC(32)))<.0006f;
    }
    void midiGrab(bool freeze) noexcept {
        if(!checkTiming()){instrument->trigger(freeze);return;}
        const unsigned e=freeze?1:0;
        if(grabHz<=0)return;
        auto due=mc6Cadence.load()?onward::bench::nextGrab(frames,grabHz):frames+grabWait;
        if(!pairEnabled())pairClock.reset();
        else if(!freeze)due=pairClock.arm(frames,!deferred[1].used && freezeWriting());
        else due=pairClock.consume(frames,due,!deferred[0].used && glitchWriting());
        if(local[2+e].load()>.5f && !deferred[e].push(due))fault=true;
    }
    int fireTimed(int span) noexcept {
        if(pairClock.engaged() && (!pairEnabled() || !live.manual || live.knobs[2]<.5f ||
            live.knobs[3]<.5f || live.knobs[22]>.5f || live.receivedBpm>0 ||
            std::abs(live.knobs[4]-float(onward::freeSize::atCC(32)))>=.0006f)){
            pairClock.reset();
        }
        if(!(deferred[0].used || deferred[1].used) || !checkTiming())return span;
        for(unsigned e=0;e<2;++e){
            auto& q=deferred[e];
            if(live.knobs[2+e]<.5f){q.clear();continue;}
            if(const auto n=q.pop(frames)){
                if(e==0 && pairClock.engaged())pairClock.dispatch(frames,n==1 && !glitchWriting());
                instrument->trigger(e!=0,n);
            }
            if(q.used)span=std::min(span,int(q.items[q.head].due-frames));
        }
        return span;
    }
    void control(int number,int value){
        using namespace onward::performance;
        if(number==56||number==111)return;
        if((number==78&&!value)||(number==14&&value!=32)||(number==51&&value)){
            pairClock.reset();
        }
        if(number==15)++mixCommand;
        if(number==104){altRequested=value>0;return;}
        if(number==93||number==107){tap();return;}
        if(number==108||number==109){midiGrab(number==109);return;}
        if(number==105||number==106){local[number==105?gHoldIndex:fHoldIndex].pending=value>0?1.f:0.f;return;}
        if(number==100){local[expIndex].pending=float(value);return;}
        if(number==68){local[polarityIndex].pending=float(value>0);return;}
        if(number==78||number==71){local[number==78?manualIndex:monoIndex].pending=float(value>0);return;}
        if(number==51){local[clockIndex].pending=float(value>0);return;}
        if(number==53){if(value<=8)local[5].pending=float(value);return;}
        for(size_t j=0;j<settingCount;++j)if(controllers[j]==number){
            local[count+j].pending=settings[j].hi==1?float(value>0):float(value);return;
        }
        constexpr int ids[]={15,25,103,102,14,-1,77,-1,24,18,22,28,16,19,23,29,17,21,27,32,33,31,-1,-1,57,-1,76,72};
        static_assert(std::size(ids)==count);
        for(size_t i=0;i<count;++i)if(ids[i]==number) {
            float v=float(value);
            if(i==0||i==1)v=study::center(v)*100;
            if(i==4&&(local[22].load()>.5f||(local[clockIndex].load()>.5f&&clock.bpm(frames)>0))){local[5].pending=std::round(value*8.f/127);return;}
            if(i==4)v=float(onward::freeSize::atCC(value));
            if(i==8)v=mapMeasuredControl(v,measuredCC,sensitivityFloorDb);
            if(spec[i].hi==2)v=float(std::clamp(value-1,0,2));
            if(spec[i].hi==1)v=float(value>0);
            if(spec[i].step>0 && spec[i].step<1)archivePoint(i,v);
            local[i].pending=v;
            if((i==2||i==3)&&!v){pairClock.reset();deferred[i-2].clear();local[i==2?gHoldIndex:fHoldIndex].pending=0;}
            return;
        }
    }
    void event(const juce::MidiMessageMetadata& metadata){
        if(metadata.numBytes>3||metadata.numBytes<1)return;
        auto m=metadata.getMessage();
        if(m.isMidiClock()){
            clock.tick(frames);
            if(local[clockIndex].load()>.5f&&clock.bpm(frames)>0){
                readPanel(true);
                const int div=instrument->clocksFor(live);
                if(clock.divisionEdge(div)&&!instrument->pulse())fault=true;
            }
        }else if(m.isMidiStart()){clock.start();}
        else if(m.isMidiStop())clock.stop();
        else if(m.isMidiContinue())clock.resume();
        else if(m.isSongPositionPointer()){clock.locate(m.getSongPositionPointerMidiBeat());}
        else if(channel.load()==0||channel.load()==m.getChannel()){
            if(m.isController())control(m.getControllerNumber(),m.getControllerValue());
            else if(m.isProgramChange()){
                const int pc=m.getProgramChangeNumber();const bool hw=pedalPrograms.load();
                if(hw&&chordDown.load())queuePedalWrite(pc);
                else recall(pc,hw);
            }
        }
    }
public:
    std::atomic<unsigned> invalidInputSamples{0};
    // Session routing, never included in presets or restored parameter snapshots.
    std::atomic<bool> misoPair{false},mc6Timing{false},mc6Cadence{false};
    std::atomic<bool> tapMode{false},altRequested{false},grabRequested{false},freezeGrab{false},outputMuted{false},fault{false};
    unsigned gestureVersion()const noexcept{return restoredPanel.load();}
    void tapTempo(){panelTap=true;}
    int pedalNumber()const noexcept{return pedalOf(selection.load());}
    struct SavePoint {
        Selection previous{};
        unsigned serial{};
        juce::String reference;
    };
    bool writeSelection(int n,const juce::String& name,SavePoint& point){
        juce::MemoryBlock stateBytes;
        captureState(stateBytes,&point);
        auto xml=getXmlFromBinary(stateBytes.getData(),int(stateBytes.getSize()));
        return xml && onward::writeSlot(n,*xml,name,onward::SlotWrite::selectedSlot);
    }
    void acknowledgeSelection(int n,const juce::String& name,const SavePoint& point){
        {
            Change change(*this);
            auto prior=point.previous;
            if(programSerial.load()!=point.serial ||
               !selection.compare_exchange_strong(prior,choice(n,-1)))return;
            session.remember(n,name,point.reference);
            displayed=point.serial;
        }
        updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
    }
    bool saveSelection(int n,const juce::String& name){
        SavePoint point;
        if(n>=0){
            if(!writeSelection(n,name,point))return false;
            refreshProgram(n);
        }else{
            // The drawer already removed the active slot. Clear only that
            // displayed selection, never an incoming program change.
            point.serial=displayed.load();
            point.previous=selection.load();
            if(int(point.previous&255u)!=session.info().pc)return true;
        }
        acknowledgeSelection(n,name,point);
        return true;
    }
    std::atomic<float>* manual=nullptr;
    std::array<bool,4> expandedSections{false,true,false,false};
    std::atomic<float> receivedClockBpm{0},hostClockBpm{0};
    std::atomic<bool> receivedSongPhase{false};
    float panelClockBpm() const noexcept {
        if(!prepared.load() || fault.load() || local[clockIndex].load()<=.5f)return 0.f;
        return panelReceiver.load(std::memory_order_relaxed);
    }
    APVTS state{*this,nullptr,"OnwardStudy576",makeLayout(grid)};
    PresetSession session;
    juce::AudioParameterBool& addHoldParameter(const char* id,const char* name){
        auto* parameter=new juce::AudioParameterBool(juce::ParameterID(id,2),name,false);
        addParameter(parameter);return *parameter;
    }
    juce::AudioParameterBool& panelHeld=addHoldParameter("glitchHold","Glitch HOLD");
    juce::AudioParameterBool& freezeHeld=addHoldParameter("freezeHold","Freeze HOLD");
    // Keep AU monitoring outside the shared tone preset and dirty reference.
    juce::AudioParameterBool* clickOn=new juce::AudioParameterBool(juce::ParameterID("click",1),"Metronome",false);
    juce::AudioParameterFloat* clickLevel=new juce::AudioParameterFloat(juce::ParameterID("clickDb",1),"Click level",juce::NormalisableRange<float>(-60,0,.5f),-30.f,"dB");
    std::atomic<int> channel{0};
    OnwardProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)){
        addParameter(clickOn);addParameter(clickLevel);
        auto bind=[&](size_t index,const char* id){
            local[index].ui=state.getParameter(id);local[index].raw=state.getRawParameterValue(id);
        };
        for(size_t i=0;i<count;++i)if(i!=7)bind(i,spec[i].id);
        for(size_t i=0;i<onward::performance::settingCount;++i)bind(count+i,onward::performance::settings[i].id);
        bind(manualIndex,"manual");bind(monoIndex,"miso");bind(expIndex,"expression");bind(polarityIndex,"polarity");
        local[gHoldIndex].ui=&panelHeld;local[fHoldIndex].ui=&freezeHeld;
        bind(trimIndex,"freezeDb");manual=state.getRawParameterValue("manual");
        bind(secondIndex,"misoRight");bind(inputIndex,"inputDb");bind(clockIndex,"clockFollow");
        for(auto* p:getParameters())for(size_t i=0;i<total;++i)
            if(local[i].ui==p&&local[i].raw)tracked[trackedCount++]=i;
        preload();
        session.initialise(state);channel=wrapperType==wrapperType_Standalone?onward::loadChannel():0;
        for(auto& entry:local)if(entry.ui){
            int i=entry.ui->getParameterIndex();
            if(unsigned(i)<edited.byIndex.size())edited.byIndex[size_t(i)]=&entry;
        }
        addListener(&edited);
        startTimerHz(40);
    }
    ~OnwardProcessor()override{stopTimer();removeListener(&edited);}
    juce::String const getName()const override{return JucePlugin_Name;}
    bool acceptsMidi()const override{return true;}bool producesMidi()const override{return false;}bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return 120.;}
    int getNumPrograms()override{return 128;}int getCurrentProgram()override{return int(selection.load()&255u);}
    void setCurrentProgram(int n)override{if(n>=0&&n<128)requested=n;}
    const juce::String getProgramName(int n)override{return onward::programLabel(n);}
    void changeProgramName(int,const juce::String&)override{}
    bool isBusesLayoutSupported(const BusesLayout& l)const override{return (l.getMainInputChannelSet()==juce::AudioChannelSet::mono()||l.getMainInputChannelSet()==juce::AudioChannelSet::stereo())&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
    void prepareToPlay(double rate,int)override{
        prepared=false;resetPending=false;panelReceiver=0.f;instrument.reset();fault=true;
        onward::AudioRoundingScope rounding;
        if(!rounding.nearest())return;
        if(rate!=44100&&rate!=48000&&rate!=96000)return;
        grabHz=int(std::lround(rate));grabWait=int(std::lround(rate*TimedGrabs::delayMs/1000.));clearTimed();
        timeline={};click.reset(rate);hostClockBpm=0.f;hostDriven=false;
        clock.reset(rate);lastTap=-1;frames=0;queuedG=queuedF=0;
        readPanel(true);
        try{instrument=std::make_unique<study::Instrument>(uint32_t(rate),live);}catch(...){return;}
        fault=false;
        setLatencySamples(instrument->latency());prepared=true;
    }
    void releaseResources()override{clearTimed();prepared=false;panelReceiver=0.f;instrument.reset();}
    void reset() noexcept override {
        // A host can request reset outside the audio callback. The consumer
        // alone touches live DSP memory, before the very next rendered sample.
        grabRequested=false;freezeGrab=false;panelTap=false;
        resetPending.store(true,std::memory_order_release);
    }
    void processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi)override{
        if(resetPending.exchange(false,std::memory_order_acquire)&&instrument){
            instrument->reset();
            clearTimed();queuedG=queuedF=0;
            timeline={};click.reset(grabHz);clock.reset(grabHz);
            lastTap=-1;frames=0;hostDriven=false;
            panelReceiver=0.f;receivedClockBpm=hostClockBpm=0.f;receivedSongPhase=false;
            fault=false;
        }
        const bool empty=b.getNumSamples()==0;
        if(!instrument||fault.load()||(!empty&&b.getNumChannels()<2)){b.clear();midi.clear();return;}
        if(empty&&midi.isEmpty())return;
        onward::AudioRoundingScope rounding;
        if(!rounding.nearest()){fault=true;b.clear();midi.clear();return;}
        auto* l=empty?nullptr:b.getWritePointer(0);auto* r=empty?nullptr:b.getWritePointer(1);
        // Sanitize only host input. Internal processing errors remain fatal.
        unsigned invalid=0;
        for(int ear=0;ear<getTotalNumInputChannels()&&ear<2;++ear){
            auto* in=ear==0?l:r;
            for(int j=0;j<b.getNumSamples();++j)if(!std::isfinite(in[j])){in[j]=0;++invalid;}
        }
        if(invalid)invalidInputSamples.fetch_add(invalid,std::memory_order_relaxed);
        if(!empty){
            auto* head=getPlayHead();
            auto pos=head?head->getPosition():juce::Optional<juce::AudioPlayHead::PositionInfo>{};
            const double tempo=pos?pos->getBpm().orFallback(0.):0.;
            const float bpm=tempo>0&&std::isfinite(tempo)?float(std::clamp(tempo,20.,300.)):0.f;
            hostClockBpm=bpm;
            timeline.begin(pos?&*pos:nullptr,getSampleRate(),bpm);
            click.begin(pos?&*pos:nullptr,clickOn->get(),clickLevel->get());
        }
        ++processedBlocks;
        recall(panelRequest.exchange(-1),true);
        recall(requested.exchange(-1));
        applyHiddenReset();
        if(panelTap.exchange(false)){Change update(*this);tap();}
        collectGrabs(empty);
        auto it=midi.cbegin();
        // A control-only callback has the same origin as the next audio
        // sample. Keep wire order, without moving the sample clock or
        // publishing an intermediate panel state between same-time groups.
        if(empty){
            Change update(*this);
            for(;it!=midi.cend()&&(*it).samplePosition<=0;++it)event(*it);
            finishPanelClock();
            midi.clear();
            return;
        }
        for(int i=0;i<b.getNumSamples();){
            if(it!=midi.cend()&&(*it).samplePosition<=i){
                Change update(*this);
                do{event(*it);++it;}while(it!=midi.cend()&&(*it).samplePosition<=i);
            }
            readPanel();
            int end=std::min(b.getNumSamples(),i+int(32-(frames&31)));
            if(it!=midi.cend())end=std::min(end,(*it).samplePosition);
            end=i+fireTimed(end-i);
            const auto untilTimeout=clock.expiresAt()-frames;
            if(live.receivedBpm>0 && untilTimeout>0 && untilTimeout<end-i)
                end=i+static_cast<int>(untilTimeout);
            if(hostDriven&&timeline.playing){
                if(timeline.split(i,end,instrument->clocksFor(live))&&!instrument->pulse()){fault=true;b.clear();break;}
            }else timeline.valid=false;
            if(!instrument->process(l+i,(getTotalNumInputChannels()==1?l:r)+i,l+i,r+i,unsigned(end-i))){fault=true;b.clear();break;}
            if(click.spacing>0 && !live.muted)for(int j=i;j<end;++j){
                const auto tick=click.sample(j);l[j]+=tick;r[j]+=tick;
            }
            frames+=end-i;i=end;
        }
        finishPanelClock();
        midi.clear();
    }
    void getStateInformation(juce::MemoryBlock& b)override{captureState(b,nullptr);}
private:
    void captureState(juce::MemoryBlock& b,SavePoint* point){
        onward::AudioRoundingScope rounding;
        if(!rounding.nearest()){b.reset();return;}
        auto tree=state.copyState();tree.setProperty("studyVersion",1,nullptr);
        // Capture the pending values, the Live return point, and the
        // clean reference from the same revision. XML creation is slower
        // than a short audio callback, so it happens only after capture.
        std::array<float,total> values{},snapshot{},reference{};
        int pedal=0,selected=-1;
        bool usePedal=false,published=false;
        juce::ValueTree meta("Selection");
        Selection captured{};
        unsigned capturedSerial=0;
        for(;;){
            const unsigned serial=programSerial.load(), revision=completedChanges.load();
            if((serial&1u)||changesInFlight.load())continue;
            const auto display=displayed.load();
            session.serialize(meta);
            capturedSerial=serial;
            captured=selection.load();
            usePedal=pedalPrograms.load();pedal=pedalOf(captured);
            for(size_t j=0;j<total;++j)values[j]=local[j].load();
            if(pedal>0)for(size_t j=0;j<total;++j)snapshot[j]=livePanel[j].load();
            published=(display==serial);
            if(!published){
                selected=activeProgram.load();
                for(size_t j=0;j<trackedCount;++j)reference[j]=clean[j].load();
            }
            if(!changesInFlight.load() && completedChanges.load()==revision &&
               programSerial.load()==serial && displayed.load()==display && selection.load()==captured)break;
        }
        for(size_t j=0;j<total;++j)if(local[j].raw && local[j].ui){
            auto child=tree.getChildWithProperty("id",local[j].ui->paramID);
            // APVTS may retain the default raw float if its normalised value
            // matches the old arm64 point. Save the exact point displayed.
            auto& range=local[j].ui->getNormalisableRange();
            if(range.interval>0 && range.interval<1 && (j<count||j==inputIndex||j==trimIndex))
                values[j]=range.snapToLegalValue(values[j]);
            if(child.isValid())child.setProperty("value",double(values[j]),nullptr);
        }
        if(point){
            point->previous=captured;
            point->serial=capturedSerial;
            std::array<float,total> saved{};
            for(size_t j=0;j<trackedCount;++j){
                auto index=tracked[j];
                saved[j]=local[index].ui->convertTo0to1(values[index]);
            }
            point->reference=juce::MemoryBlock(saved.data(),trackedCount*sizeof(float)).toBase64Encoding();
        }
        if(!published){
            juce::String title,encoded;
            if(selected>=0&&selected<128){
                {const juce::ScopedLock guard(metadataLock);title=cache[size_t(selected)].title;}
                encoded=juce::MemoryBlock(reference.data(),trackedCount*sizeof(float)).toBase64Encoding();
            }
            meta.setProperty("hsActive",selected,nullptr);meta.setProperty("hsName",title,nullptr);
            if(selected>=0)meta.setProperty("hsReference",encoded,nullptr);
            else meta.removeProperty("hsReference",nullptr);
        }
        tree.setProperty("hsActive",meta["hsActive"],nullptr);
        tree.setProperty("hsName",meta["hsName"],nullptr);
        tree.setProperty("gHeld",values[2]>.5f && values[gHoldIndex]>.5f,nullptr);
        tree.setProperty("fHeld",values[3]>.5f && values[fHoldIndex]>.5f,nullptr);
        tree.setProperty("pedalPrograms",usePedal,nullptr);
        tree.setProperty("pedalSlot",pedal,nullptr);
        if(pedal>0)tree.setProperty("panelLiveValues",juce::MemoryBlock(snapshot.data(),sizeof(snapshot)).toBase64Encoding(),nullptr);
        else tree.removeProperty("panelLiveValues",nullptr);
        // A new reference follows the Live snapshot, just as in an
        // immediate save before the editor displays the program.
        // setProperty keeps the position of an existing legacy field.
        if(meta.hasProperty("hsReference"))
            tree.setProperty("hsReference",meta["hsReference"],nullptr);
        else if(tree["hsReference"].toString().isNotEmpty())
            tree.removeProperty("hsReference",nullptr);
        if(auto xml=tree.createXml()){
            onward::diskSound(*xml);
            if(!point){
                xml->setAttribute("inputChannel",channel.load());
                xml->setAttribute("auPair",misoPair.load());
                xml->setAttribute("auMC6",mc6Timing.load());
                xml->setAttribute("auCadence",mc6Cadence.load());
                for(auto id:{"click","clickDb"}){
                    auto* c=xml->createNewChildElement("PARAM");
                    c->setAttribute("id",id);
                    c->setAttribute("value",id[5]?clickLevel->get():float(clickOn->get()));
                }
            }
            copyXmlToBinary(*xml,b);
        }
    }
public:
    void setStateInformation(const void* data,int bytes)override{
        onward::AudioRoundingScope rounding;
        if(!rounding.nearest())return;
        auto xml=getXmlFromBinary(data,bytes);
        const bool auSession=xml && xml->hasTagName("OnwardGlitch") && xml->hasAttribute("inputChannel");
        float monitor=0,db=-30;
        if(auSession){
            auto* on=xml->getChildByAttribute("id","click");
            auto* level=xml->getChildByAttribute("id","clickDb");
            if((on||level)&&(!on||!level||!readNumber(*on,"value",monitor)||!readNumber(*level,"value",db)
                ||(monitor!=0&&monitor!=1)||db< -60||db>0))return;
            // 0.2.54 AU stored the two metronome controls after Manual.
            juce::MemoryBlock reference;
            if(reference.fromBase64Encoding(xml->getStringAttribute("hsReference"))&&reference.getSize()==48*sizeof(float)){
                reference.removeSection(27*sizeof(float),2*sizeof(float));
                xml->setAttribute("hsReference",reference.toBase64Encoding());
            }
        }
        if(xml&&xml->hasTagName("OnwardGlitch")){
            if(!onward::internalSound(*xml)||!validateSound(*xml,false))return;
        }
        if(!xml||!(xml->hasTagName("OnwardStudy576")||(xml->hasTagName("OnwardStudy216")||xml->hasTagName("OnwardStudy219")||xml->hasTagName("OnwardStudy220")||xml->hasTagName("OnwardStudy222")||xml->hasTagName("OnwardStudy227")||xml->hasTagName("OnwardStudy230")||xml->hasTagName("OnwardStudy232")||xml->hasTagName("OnwardStudy235")||xml->hasTagName("OnwardStudy239")||xml->hasTagName("OnwardStudy240")||xml->hasTagName("OnwardStudy245")||xml->hasTagName("OnwardStudy313")||xml->hasTagName("OnwardStudy327")||xml->hasTagName("OnwardStudy342")||xml->hasTagName("OnwardStudy354")||xml->hasTagName("OnwardStudy357")||xml->hasTagName("OnwardStudy367")||xml->hasTagName("OnwardStudy377")||xml->hasTagName("OnwardStudy387")||xml->hasTagName("OnwardStudy412")||xml->hasTagName("OnwardStudy431")||xml->hasTagName("OnwardStudy444")||xml->hasTagName("OnwardStudy455")||xml->hasTagName("OnwardStudy466")||xml->hasTagName("OnwardStudy476")||xml->hasTagName("OnwardStudy490")||xml->hasTagName("OnwardStudy496")||xml->hasTagName("OnwardStudy504")||xml->hasTagName("OnwardStudy509")||xml->hasTagName("OnwardStudy525")||xml->hasTagName("OnwardStudy532")||xml->hasTagName("OnwardStudy537")||xml->hasTagName("OnwardStudy542")||xml->hasTagName("OnwardStudy552")||xml->hasTagName("OnwardStudy556")||xml->hasTagName("OnwardStudy559")||xml->hasTagName("OnwardStudy565")||xml->hasTagName("OnwardStudy569")||xml->hasTagName("OnwardStudy573")||xml->hasTagName("OnwardStudy307")||xml->hasTagName("OnwardStudy288")||xml->hasTagName("OnwardStudy285")||xml->hasTagName("OnwardStudy282")||xml->hasTagName("OnwardStudy278")||xml->hasTagName("OnwardStudy270")||xml->hasTagName("OnwardStudy265")||xml->hasTagName("OnwardStudy262")))||xml->getStringAttribute("studyVersion")!="1"||!validateSound(*xml,false))return;
        xml->setTagName("OnwardStudy576");
        auto tree=juce::ValueTree::fromXml(*xml);if(!tree.isValid())return;
        if(auSession){
            channel=std::clamp(xml->getIntAttribute("inputChannel",0),0,16);
            misoPair=xml->getBoolAttribute("auPair");mc6Timing=xml->getBoolAttribute("auMC6");
            mc6Cadence=mc6Timing.load()&&xml->getBoolAttribute("auCadence");
            *clickOn=monitor>.5f;*clickLevel=db;
            for(auto key:{"inputChannel","auPair","auMC6","auCadence"})tree.removeProperty(key,nullptr);
        }
        Restore updating(*this);
        resetRequested=false;displayed=programSerial.load();requested=-1;for(auto& a:local)a.pending=-999;
        // A validated restore supersedes unconsumed editor actions.
        // Already processed audio and incoming clock events are unaffected.
        panelTap=false;grabRequested=false;freezeGrab=false;
        // A half-finished two-foot command must never write this new sound.
        chordDown=false;
        ++restoredPanel;
        panelRequest=-1;pedalPrograms=false;
        const auto nPedal=xml->getIntAttribute("pedalSlot",0);
        int restoredPedal=nPedal<0?-1:0;
        if(nPedal>0&&nPedal<=122){
            juce::MemoryBlock data;
            std::array<float,total> snapshot;
            if(data.fromBase64Encoding(tree["panelLiveValues"].toString())&&data.getSize()==sizeof(snapshot)){
                std::memcpy(snapshot.data(),data.getData(),sizeof(snapshot));bool good=true;
                for(size_t j=0;j<total;++j){
                    if(!std::isfinite(snapshot[j])){good=false;break;}
                    if(local[j].ui)snapshot[j]=local[j].fromFile(snapshot[j]);
                }
                if(good){for(size_t j=0;j<total;++j)livePanel[j]=snapshot[j];restoredPedal=nPedal;}
            }
        }
        for(size_t i=0;i<total;++i)if(local[i].raw){
            auto* e=xml->getChildByAttribute("id",local[i].ui->paramID);
            float x;if(e&&readNumber(*e,"value",x))archivePoint(i,x);
        }
        state.replaceState(tree);
        panelHeld=xml->getBoolAttribute("gHeld")&&local[2].load()>.5f;
        freezeHeld=xml->getBoolAttribute("fHeld")&&local[3].load()>.5f;
        int n=std::clamp(xml->getIntAttribute("hsActive",-1),-1,127);
        selection=choice(n,restoredPedal);session.remember(n,xml->getStringAttribute("hsName"),tree["hsReference"].toString());
    }
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
};
