    // The producer only copies numeric parameter data into preallocated
    // storage. APVTS serialization and all slot I/O run on the timer.
    struct WriteRequest {std::array<float,total> v{};int n=-1;};
    std::array<WriteRequest,16> pendingWrites{};
    juce::AbstractFifo writeQueue{int(pendingWrites.size())};
    void queuePedalWrite(int pc)noexcept{
        if(pc<1||pc>122)return;
        auto token=writeQueue.write(1);
        if(token.blockSize1!=1){++missedWrites;return;}
        auto& target=pendingWrites[size_t(token.startIndex1)];
        for(size_t i=0;i<total;++i)target.v[i]=local[i].load();
        target.n=pc;
    }
    void performWrites(){
        while(writeQueue.getNumReady()>0){
            WriteRequest item;
            {auto token=writeQueue.read(1);if(!token.blockSize1)break;item=pendingWrites[size_t(token.startIndex1)];}
            juce::XmlElement xml("OnwardStudy576");
            xml.setAttribute("studyVersion",1);
            for(size_t i=0;i<total;++i){
                auto& value=local[i];if(!value.raw||!value.ui)continue;
                auto* entry=xml.createNewChildElement("PARAM");
                entry->setAttribute("id",value.ui->paramID);
                entry->setAttribute("value",double(value.fromFile(item.v[i])));
            }
            xml.setAttribute("gHeld",item.v[2]>.5f&&item.v[gHoldIndex]>.5f);
            xml.setAttribute("fHeld",item.v[3]>.5f&&item.v[fHoldIndex]>.5f);
            bool ok=validateSound(xml,false)&&onward::writeSlot(item.n,xml,"Pedal "+juce::String(item.n),onward::SlotWrite::selectedSlot);
            if(ok){refreshProgram(item.n);lastWrite=item.n;++writesDone;}
            else ++missedWrites;
        }
    }
public:
    std::atomic<bool> chordDown{false};
    std::atomic<unsigned> writesDone{0},missedWrites{0};
    std::atomic<int> lastWrite{-1};
private:
