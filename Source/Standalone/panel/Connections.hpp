#pragma once
namespace ui {
class Connections final:public Form {
    struct PairBox final:ComboBox {
        StringArray names;
        void describe(){
            int i=getSelectedId()-2;
            setTooltip(i<0?String{}:names[i]+(i+1<names.size()?" + "+names[i+1]:String{}));
        }
    };
    PairBox input,output;
    ComboBox audio,midi,channels,source;
    TextButton *connect=nullptr,*mute=nullptr,*stereo=nullptr,*mono=nullptr,*inputMute=nullptr;
    Label* status=nullptr;
    Array<MidiDeviceInfo> ports;
    bool pending=false,midiDirty=false;
    StandalonePluginHolder* holder()const{
        auto* h=StandalonePluginHolder::getInstance();
        return h&&h->processor.get()==&p?h:nullptr;
    }
    void message(const String& text){status->setText(text,dontSendNotification);status->setTooltip(text);}
    void mark(){pending=true;connect->setButtonText("APPLY");}
    static void pairs(PairBox& box,const StringArray& names,const BigInteger& current){
        box.names=names;box.clear(dontSendNotification);
        box.addItem("Current",1);box.setSelectedId(1,dontSendNotification);
        for(int i=0;i<names.size();i+=2){
            int n=jmin(2,names.size()-i);
            const auto number=String(i+1)+(n==2?String(" / ")+String(i+2):String());
            box.addItem(number,i+2);
            if(current.findNextSetBit(0)==i && current.countNumberOfSetBits()==n && current[i+n-1])
                box.setSelectedId(i+2,dontSendNotification);
        }
    }
    void inspect(){
        auto* h=holder();if(!h)return;
        auto& dm=h->deviceManager;auto* t=dm.getCurrentDeviceTypeObject();
        if(!t)return;
        const auto name=audio.getText();
        std::unique_ptr<AudioIODevice> probe(t->createDevice(name,name));
        if(!probe){message("Device unavailable");return;}
        pairs(input,probe->getInputChannelNames(),{});pairs(output,probe->getOutputChannelNames(),{});
        if(input.getNumItems()>1)input.setSelectedItemIndex(1,dontSendNotification);
        if(output.getNumItems()>1)output.setSelectedItemIndex(1,dontSendNotification);
        input.describe();output.describe();mark();
    }
    void apply(){
        auto* h=holder();if(!h)return;
        auto& dm=h->deviceManager;
        if(!pending){
            if(dm.getCurrentAudioDevice())dm.closeAudioDevice();else dm.restartLastAudioDevice();
            scan();return;
        }
        auto before=dm.getAudioDeviceSetup(),cfg=before;
        if(audio.getSelectedId()>1)cfg.inputDeviceName=cfg.outputDeviceName=audio.getText();
        auto assign=[](PairBox& box,BigInteger& bits,bool& defaults){
            int i=box.getSelectedId()-2;
            if(i<0)return;
            bits.clear();bits.setRange(i,i+1<box.names.size()?2:1,true);defaults=false;
        };
        assign(input,cfg.inputChannels,cfg.useDefaultInputChannels);
        assign(output,cfg.outputChannels,cfg.useDefaultOutputChannels);
        if(cfg!=before && (audio.getSelectedId()>1 || cfg.inputChannels!=before.inputChannels || cfg.outputChannels!=before.outputChannels)){
            auto error=dm.setAudioDeviceSetup(cfg,true);
            if(error.isNotEmpty()){
                dm.setAudioDeviceSetup(before,true);scan();message(error);return;
            }
        }
        const int selected=midiDirty?midi.getSelectedId()-3:-2;
        if(selected>=-1){
            if(selected>=0){
                if(selected>=ports.size()){scan();return;}
                const auto port=ports[selected].identifier;
                dm.setMidiInputDeviceEnabled(port,true);
                if(!dm.isMidiInputDeviceEnabled(port)){message("MIDI unavailable");return;}
            }
            for(int i=0;i<ports.size();++i)if(i!=selected&&dm.isMidiInputDeviceEnabled(ports[i].identifier))
                dm.setMidiInputDeviceEnabled(ports[i].identifier,false);
        }
        scan();
    }
    void mode(bool useMono){
        auto* m=p.state.getParameter("miso");m->beginChangeGesture();m->setValueNotifyingHost(useMono?1:0);m->endChangeGesture();update();
    }
public:
    explicit Connections(OnwardProcessor& proc):Form(proc){
        setComponentID("connections");setSize(564,303);heading("I/O",564);
        label("AUDIO",18,45,90,21,14,true);
        inputMute=&action("muteInput","MUTE INPUT",177,43,132,24);
        inputMute->onClick=[this]{if(auto* h=holder())h->getMuteInputValue().setValue(!bool(h->getMuteInputValue().getValue()));update();};
        label("Device",18,72,60,28);put(audio,"audioDevice",80,72,197,28);
        action("scanAudio",String::fromUTF8("↻"),280,72,29,28).onClick=[this]{scan(true);};
        label("Input mode",18,105,86,28);
        mono=&action("miso","MISO",99,105,60,28);stereo=&action("stereo","STEREO",161,105,74,28);
        mono->onClick=[this]{mode(true);};stereo->onClick=[this]{mode(false);};
        put(source,"misoRight",237,105,72,28);source.addItemList({"In 1","In 2","1 + 2"},1);
        source.setTooltip(String::fromUTF8("双线相加时左取输入 1，右取 1 + 2。请预留余量。"));
        source.onChange=[this]{
            int n=source.getSelectedId();
            if(n!=3){auto* v=p.state.getParameter("misoRight");v->beginChangeGesture();v->setValueNotifyingHost(n==2?1:0);v->endChangeGesture();}
            p.misoPair=n==3;
        };
        label("INPUT",18,138,59,28);label("OUTPUT",18,172,59,28);
        put(input,"inputPair",80,138,229,28);put(output,"outputPair",80,172,229,28);
        label("MIDI",334,45,100,21,14,true);label("Device",334,72,57,28);
        put(midi,"midiDevice",390,72,125,28);
        action("scanMidi",String::fromUTF8("↻"),517,72,30,28).onClick=[this]{scan();};
        label("Channel",334,105,72,28);put(channels,"midiChannel",408,105,139,28);
#include "MidiMenu.inc"
        channels.setTooltip(String::fromUTF8("选择 MIDI 输入通道及 MC6 抓取时序。"));
        status=&label("",334,139,213,28,13);
        auto& advanced=action("audioSettings","AUDIO / MIDI SETTINGS",333,171,214,29);
        advanced.onClick=[this]{if(auto* h=holder()){
            if(auto* box=findParentComponentOfClass<CallOutBox>())box->dismiss();
            h->showAudioSettingsDialog();
        }};
        label("IN GAIN",18,219,65,28,13,true);slider("inputDb",83,219,226,28,true,66);
        label("OUT GAIN",18,255,65,28,13,true);slider("level",83,255,226,28,true,66);
        mute=&action("mute","MUTE",332,219,215,28);mute->onClick=[this]{p.outputMuted=!p.outputMuted.load();update();};
        connect=&action("connect","CONNECT",332,255,215,30);connect->getProperties().set("primary",true);
        connect->onClick=[this]{apply();};
        audio.onChange=[this]{inspect();};input.onChange=output.onChange=[this]{input.describe();output.describe();mark();};midi.onChange=[this]{midiDirty=true;mark();};
        for(auto* c:std::initializer_list<ComboBox*>{&audio,&input,&output,&midi})c->setTextWhenNothingSelected("None");
        for(auto* c:std::initializer_list<Component*>{connect,inputMute,&advanced,&audio,&input,&output,&midi})
            c->setEnabled(holder()!=nullptr);
        update();
    }
    void scan(bool rescan=false){
        auto* h=holder();if(!h){message("No audio device");return;}
        auto& dm=h->deviceManager;auto cfg=dm.getAudioDeviceSetup();
        audio.clear(dontSendNotification);
        audio.addItem(cfg.outputDeviceName.isEmpty()?"Current":cfg.inputDeviceName!=cfg.outputDeviceName?"Separate I/O":cfg.outputDeviceName,1);
        audio.setSelectedId(1,dontSendNotification);
        if(auto* t=dm.getCurrentDeviceTypeObject()){
            if(rescan)t->scanForDevices();
            auto in=t->getDeviceNames(true);
            for(auto name:t->getDeviceNames(false))if(in.contains(name)&&name!=audio.getText())audio.addItem(name,audio.getNumItems()+1);
        }
        auto* d=dm.getCurrentAudioDevice();
        pairs(input,d?d->getInputChannelNames():StringArray{},cfg.inputChannels);
        pairs(output,d?d->getOutputChannelNames():StringArray{},cfg.outputChannels);
        input.describe();output.describe();
        ports=MidiInput::getAvailableDevices();midi.clear(dontSendNotification);
        int selected=2,n=0;
        midi.addItem("Off",2);
        for(int i=0;i<ports.size();++i){
            midi.addItem(ports[i].name,i+3);
            if(dm.isMidiInputDeviceEnabled(ports[i].identifier)){++n;selected=i+3;}
        }
        if(n>1){midi.addItem("Multiple inputs",1);selected=1;}
        midi.setSelectedId(selected,dontSendNotification);
        pending=false;midiDirty=false;connect->setButtonText(d?"DISCONNECT AUDIO":"CONNECT AUDIO");
        message(d?String(d->getCurrentSampleRate()/1000.,1)+" kHz   /   "+String(d->getCurrentBufferSizeSamples())+" samples":"Audio disconnected");
        update();
    }
    void update(){
        const bool monoOn=p.state.getRawParameterValue("miso")->load()>.5f;
        mono->setToggleState(monoOn,dontSendNotification);stereo->setToggleState(!monoOn,dontSendNotification);
        source.setEnabled(monoOn);
        source.setSelectedId(p.misoPair.load()?3:p.state.getRawParameterValue("misoRight")->load()>.5f?2:1,dontSendNotification);
        mute->setToggleState(p.outputMuted.load(),dontSendNotification);
        if(auto* h=holder())inputMute->setToggleState(bool(h->getMuteInputValue().getValue()),dontSendNotification);
        if(channels.getSelectedId()<100)channels.setSelectedId(p.channel.load()+1,dontSendNotification);
    }
    void paint(Graphics& g)override{Form::paint(g);g.setColour(Style::ink().withAlpha(.17f));g.drawHorizontalLine(208,18,546);g.drawVerticalLine(321,46,286);}
};
}
