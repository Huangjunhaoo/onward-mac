    // Only the message/creation thread reads files. A slot is published after
    // full decoding. The processing thread never waits for a writer.
    static_assert(std::atomic<float>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free);
    struct Snapshot {
        std::array<std::atomic<float>,total> values{};
        std::atomic<unsigned> version{0};
        std::atomic<bool> valid{false},guide{false};
        juce::String title; // non-realtime readers only
    };
    std::array<Snapshot,128> cache{};
    std::array<size_t,total> tracked{};
    size_t trackedCount=0;
    juce::CriticalSection metadataLock;
    std::array<std::atomic<float>,total> clean{};
    std::atomic<unsigned> programSerial{0},displayed{0};
    std::atomic<int> activeProgram{-1};
    std::atomic_flag loading=ATOMIC_FLAG_INIT;
    inline static std::atomic<unsigned> fileChange{0};
    unsigned seenFiles=0;
    void decode(int n){
        const juce::ScopedLock guard(metadataLock);
        auto xml=onward::readSlot(n);
        auto& slot=cache[size_t(n)];
        std::array<float,total> params{};params.fill(-999.f);
        bool ok=false;juce::String title;
        if(xml && (xml->getBoolAttribute("guideRecipe") || validateSound(*xml,false))){
            bool guide=xml->getBoolAttribute("guideRecipe");
            title=xml->getStringAttribute("presetName");
            bool invalid=false;
            for(auto* item:xml->getChildIterator()){
                if(!item->hasTagName("PARAM"))continue;
                const auto id=item->getStringAttribute("id");
                for(size_t j=0;j<total;++j){
                    auto& l=local[j];if(!l.raw||!l.ui||l.ui->paramID!=id)continue;
                    const double v=item->getDoubleAttribute("value",NAN);
                    if(!std::isfinite(v)||params[j]!=-999.f||std::abs(v)>1.e6){invalid=true;break;}
                    params[j]=l.fromFile(float(v));ok=true;break;
                }
            }
            if(!guide){
                if(xml->getStringAttribute("studyVersion")!="1")invalid=true;
                for(size_t j=0;j<trackedCount;++j)if(params[tracked[j]]==-999.f)invalid=true;
            }
            params[gHoldIndex]=float(xml->getBoolAttribute("gHeld")&&params[2]>.5f);
            params[fHoldIndex]=float(xml->getBoolAttribute("fHeld")&&params[3]>.5f);
            ok=ok&&!invalid;
        }
        ++slot.version;
        slot.guide=xml&&xml->getBoolAttribute("guideRecipe");slot.title=title;slot.valid=ok;
        for(size_t j=0;j<total;++j)slot.values[j]=params[j];
        ++slot.version;
    }
    void preload(){
        seenFiles=fileChange.load();
        for(int pc=0;pc<128;++pc)decode(pc);
    }
    std::array<std::atomic<float>,total> livePanel{};
    // The hardware path has its own selector. Global software I/O and
    // the expression jack are independent of pedal memory.
    static bool portable(size_t j){
        return j!=7 && j!=25 && j!=inputIndex && j!=trimIndex && j!=secondIndex && j!=expIndex && j!=clockIndex;
    }
    void recall(int n,bool pedal=false) noexcept {
        if(pedal && (n<0 || n>122))return;
        if(pedal && n==0){
            if(pedalNumber()<=0)return;
            if(loading.test_and_set()){++programConflicts;return;}
            ++programSerial;
            for(size_t j=0;j<total;++j)if(portable(j)){float x=livePanel[j].load();archivePoint(j,x);local[j].pending=x;}
            selection=choice(0,0);activeProgram=-1;++programSerial;loading.clear();return;
        }
        if(n<0||n>=128)return;
        auto& slot=cache[size_t(n)];
        unsigned before=slot.version.load();
        if(before&1){++programConflicts;return;}
        if(!slot.valid.load() || (pedal && slot.guide.load()))return;
        std::array<float,total> params;
        for(size_t j=0;j<total;++j)params[j]=slot.values[j].load();
        if(slot.version.load()!=before || loading.test_and_set()){++programConflicts;return;}
        ++programSerial;
        if(pedal && pedalNumber()<=0)for(size_t j=0;j<total;++j)livePanel[j]=local[j].load();
        for(size_t j=0;j<total;++j)if(params[j]!=-999.f && (!pedal || portable(j))){archivePoint(j,params[j]);local[j].pending=params[j];}
        for(size_t j=0;j<trackedCount;++j){
            auto& value=local[tracked[j]];
            clean[j]=value.ui->convertTo0to1(value.load());
        }
        selection=choice(n,pedal?n:-1);activeProgram=n;++programSerial;
        loading.clear();
    }
    bool programInfo(int& n,juce::String& title,juce::String& reference,unsigned& serial){
        serial=programSerial.load();
        if((serial&1)||serial==displayed.load())return false;
        n=activeProgram.load();
        if(n<0){title.clear();reference.clear();return programSerial.load()==serial;}
        if(n>=128)return false;
        const juce::ScopedLock guard(metadataLock);
        std::array<float,total> data;
        for(size_t j=0;j<trackedCount;++j)data[j]=clean[j].load();
        title=cache[size_t(n)].title;
        if(programSerial.load()!=serial)return false;
        reference=juce::MemoryBlock(data.data(),trackedCount*sizeof(float)).toBase64Encoding();
        return true;
    }
    std::atomic<bool> resetRequested{false};
    void applyHiddenReset() noexcept {
        if(!resetRequested.exchange(false))return;
        Change update(*this);
        for(int i:{1,8,11,15,18,19,20,21})local[i].pending=spec[i].initial;
        constexpr auto depth=onward::performance::depth;
        local[count+depth].pending=onward::performance::settings[depth].initial;
    }
    void timerCallback()override{
        performWrites();
        if(seenFiles!=fileChange.load())preload();
        // The audio thread normally consumes program changes. No wall
        // clock is read there. If it stops, keep the panel responsive.
        const auto progress=processedBlocks.load();
        const double now=juce::Time::getMillisecondCounterHiRes();
        if(progress!=seenBlocks){seenBlocks=progress;lastActivity=now;}
        const bool quiet=!prepared.load() || now-lastActivity>=75.;
        const bool programs=quiet&&(panelRequest.load()>=0||requested.load()>=0);
        if(programs||resetRequested.load()){
            Restore publishing(*this);
            if(programs&&processedBlocks.load()==progress){
                auto next=panelRequest.exchange(-1);if(next>=0)recall(next,true);
                auto pc=requested.exchange(-1);
                if(pc>=0){decode(pc);recall(pc);}
            }
            applyHiddenReset();
        }
        for(auto& v:local)v.commit();
        int n;unsigned serial;juce::String title,reference;
        if(programInfo(n,title,reference,serial)){
            session.remember(n,title,reference);displayed=serial;
            updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
        }
    }
public:
    std::atomic<unsigned> programConflicts{0};
    std::atomic<int> panelRequest{-1};
    std::atomic<bool> pedalPrograms{false};
    void resetHidden(){resetRequested=true;}
    void choosePedal(int n){if(n>=0&&n<=122)panelRequest=n;}
    bool pedalAvailable(int n) const {return n==0||(n>0&&n<=122&&cache[size_t(n)].valid&&!cache[size_t(n)].guide);}
    bool storePedal(int n){
        if(n<1||n>122)return false;
        if(!onward::storeProgram(n,*this,"Pedal "+juce::String(n),onward::SlotWrite::selectedSlot))return false;
        refreshProgram(n);return pedalAvailable(n);
    }
    unsigned libraryRevision() const {return fileChange.load();}
    bool slotTitle(int pc,juce::String& name){
        if(!juce::isPositiveAndBelow(pc,128))return false;
        const juce::ScopedLock guard(metadataLock);
        name=cache[size_t(pc)].title;
        return cache[size_t(pc)].valid.load();
    }
    void refreshProgram(int n){if(n>=0&&n<128){decode(n);++fileChange;}}
private:
