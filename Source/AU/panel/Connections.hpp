#pragma once
namespace ui {
class Connections final:public Form {
    TextButton *mono,*stereo,*mute;
    ComboBox channels,source;
    void mode(bool useMono){
        auto* m=p.state.getParameter("miso");m->beginChangeGesture();m->setValueNotifyingHost(useMono?1:0);m->endChangeGesture();update();
    }
public:
    explicit Connections(OnwardProcessor& proc):Form(proc){
        setComponentID("connections");setSize(500,212);heading("I/O",500);
        label("Input mode",18,56,86,28);
        mono=&action("miso","MISO",99,56,60,28);stereo=&action("stereo","STEREO",161,56,74,28);
        mono->onClick=[this]{mode(true);};stereo->onClick=[this]{mode(false);};
        put(source,"misoRight",237,56,72,28);source.addItemList({"In 1","In 2","1 + 2"},1);
        source.setTooltip(String::fromUTF8("双线相加时左取输入 1，右取 1 + 2。请预留余量。"));
        source.onChange=[this]{
            int n=source.getSelectedId();
            if(n!=3){auto* v=p.state.getParameter("misoRight");v->beginChangeGesture();v->setValueNotifyingHost(n==2?1:0);v->endChangeGesture();}
            p.misoPair=n==3;
        };
        label("MIDI",326,56,45,28,13,true);put(channels,"midiChannel",372,56,110,28);
#include "MidiMenu.inc"
        label("IN GAIN",18,94,74,28,13,true);slider("inputDb",98,94,211,28,true,66);
        label("OUT GAIN",18,128,76,28,13,true);slider("level",98,128,211,28,true,66);
        mute=&action("mute","MUTE",326,94,156,28);
        mute->onClick=[this]{p.outputMuted=!p.outputMuted.load();update();};
        auto& click=action("click","METRONOME",326,128,156,28);
        click.setClickingTogglesState(true);
        buttons.push_back(std::make_unique<ButtonParameterAttachment>(*p.clickOn,click,nullptr));
        auto& gain=make<Slider>("clickDb",98,162,211,28);
        gain.setSliderStyle(Slider::LinearHorizontal);
        gain.setTextBoxStyle(Slider::TextBoxRight,false,66,28);
        gain.setTextValueSuffix(" dB");
        sliders.push_back(std::make_unique<SliderParameterAttachment>(*p.clickLevel,gain,nullptr));
        label("CLICK",18,162,74,28,13,true);
        label("Tempo from host",326,162,156,28,13);
        update();
    }
    void scan(){update();}
    void update(){
        const bool monoOn=p.state.getRawParameterValue("miso")->load()>.5f;
        mono->setToggleState(monoOn,dontSendNotification);stereo->setToggleState(!monoOn,dontSendNotification);
        source.setEnabled(monoOn);
        source.setSelectedId(p.misoPair.load()?3:p.state.getRawParameterValue("misoRight")->load()>.5f?2:1,dontSendNotification);
        mute->setToggleState(p.outputMuted.load(),dontSendNotification);
        channels.setSelectedId(p.channel.load()+1,dontSendNotification);
    }
};
}
