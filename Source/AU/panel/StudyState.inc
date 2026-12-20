    // Main-thread file ingress. Only complete, named program layouts are
    // accepted. Positional snapshots from another application never become
    // the saved/dirty reference in this library.
    static bool readNumber(const juce::XmlElement& xml,const char* key,float& out){
        if(!xml.hasAttribute(key))return false;
        const auto text=xml.getStringAttribute(key).trim();
        if(text.isEmpty())return false;
        std::istringstream token(text.toStdString());
        token.imbue(std::locale::classic());
        return (token>>out) && token.eof() && std::isfinite(out);
    }
    bool validateSound(const juce::XmlElement& xml,bool legacy)const{
        std::array<bool,total> seen{};
        bool click=false,db=false;
        for(auto* item:xml.getChildIterator()){
            if(!item->hasTagName("PARAM")||item->getNumChildElements()!=0)return false;
            float x;if(!readNumber(*item,"value",x))return false;
            auto key=item->getStringAttribute("id");
            if(legacy && key=="click"){if(click||!(x==0||x==1))return false;click=true;continue;}
            if(legacy && key=="clickDb"){if(db||x< -60||x>0)return false;db=true;continue;}
            size_t j=0;
            for(;j<total;++j)if(local[j].raw && local[j].ui->paramID==key)break;
            if(j==total || seen[j])return false;
            if(legacy && (j==clockIndex||j==expIndex||j==polarityIndex))return false;
            auto& range=local[j].ui->getNormalisableRange();
            if(x<range.start || x>range.end)return false;
            if(range.interval>=1.f && std::round(x)!=x)return false;
            seen[j]=true;
        }
        for(size_t i=0;i<trackedCount;++i){
            size_t j=tracked[i];
            if(legacy && (j==clockIndex||j==expIndex||j==polarityIndex))continue;
            if(!seen[j])return false;
        }
        if(!legacy)for(const auto* key:{"gHeld","fHeld"}){
            const auto v=xml.getStringAttribute(key,"0");
            if(v!="0"&&v!="1")return false;
        }
        return click==db;
    }
public:
    bool importSound(const juce::File& file){
        juce::MemoryBlock data;
        if(!file.existsAsFile()||file.getSize()<9||file.getSize()>1024*1024||!file.loadFileAsData(data))return false;
        auto xml=getXmlFromBinary(data.getData(),int(data.getSize()));
        if(!xml)return false;
        if(!onward::internalSound(*xml))return false;
        if(!((xml->hasTagName("OnwardStudy216")||xml->hasTagName("OnwardStudy219")||xml->hasTagName("OnwardStudy220")||xml->hasTagName("OnwardStudy222")||xml->hasTagName("OnwardStudy227")||xml->hasTagName("OnwardStudy230")||xml->hasTagName("OnwardStudy232")||xml->hasTagName("OnwardStudy235")||xml->hasTagName("OnwardStudy239")||xml->hasTagName("OnwardStudy240")||xml->hasTagName("OnwardStudy245")||xml->hasTagName("OnwardStudy313")||xml->hasTagName("OnwardStudy327")||xml->hasTagName("OnwardStudy342")||xml->hasTagName("OnwardStudy354")||xml->hasTagName("OnwardStudy357")||xml->hasTagName("OnwardStudy367")||xml->hasTagName("OnwardStudy377")||xml->hasTagName("OnwardStudy387")||xml->hasTagName("OnwardStudy412")||xml->hasTagName("OnwardStudy431")||xml->hasTagName("OnwardStudy444")||xml->hasTagName("OnwardStudy455")||xml->hasTagName("OnwardStudy466")||xml->hasTagName("OnwardStudy476")||xml->hasTagName("OnwardStudy490")||xml->hasTagName("OnwardStudy496")||xml->hasTagName("OnwardStudy504")||xml->hasTagName("OnwardStudy509")||xml->hasTagName("OnwardStudy525")||xml->hasTagName("OnwardStudy532")||xml->hasTagName("OnwardStudy537")||xml->hasTagName("OnwardStudy542")||xml->hasTagName("OnwardStudy552")||xml->hasTagName("OnwardStudy556")||xml->hasTagName("OnwardStudy559")||xml->hasTagName("OnwardStudy565")||xml->hasTagName("OnwardStudy569")||xml->hasTagName("OnwardStudy573")||xml->hasTagName("OnwardStudy307")||xml->hasTagName("OnwardStudy288")||xml->hasTagName("OnwardStudy285")||xml->hasTagName("OnwardStudy282")||xml->hasTagName("OnwardStudy278")||xml->hasTagName("OnwardStudy270")||xml->hasTagName("OnwardStudy265")||xml->hasTagName("OnwardStudy262"))||xml->hasTagName("OnwardStudy576"))||xml->getStringAttribute("studyVersion")!="1")return false;
        if(!validateSound(*xml,false))return false;
        auto params=std::make_unique<juce::XmlElement>("OnwardStudy576");
        for(auto* item:xml->getChildIterator()){
            auto key=item->getStringAttribute("id");
            if(key=="click"||key=="clickDb")continue;
            params->addChildElement(new juce::XmlElement(*item));
        }
        for(auto key:{"gHeld","fHeld"})params->setAttribute(key,xml->getBoolAttribute(key));
        params->setAttribute("studyVersion",1);
        params->setAttribute("pedalSlot",0);
        params->setAttribute("pedalPrograms",pedalPrograms.load());
        params->setAttribute("hsActive",-1);
        params->setAttribute("hsName",xml->getStringAttribute("presetName",file.getFileNameWithoutExtension()).substring(0,64));
        if(!validateSound(*params,false))return false;
        juce::MemoryBlock stateBytes;copyXmlToBinary(*params,stateBytes);
        setStateInformation(stateBytes.getData(),int(stateBytes.getSize()));return true;
    }
private:
