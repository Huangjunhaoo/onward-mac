#pragma once
namespace ui {
using namespace juce;
using Style=onwardUI::DesignStyle;
inline void primaryChoice(ComboBox& b){
    b.setColour(ComboBox::backgroundColourId,Style::cream());
    b.setColour(ComboBox::textColourId,Style::charcoal());
}
struct Form:Component {
    OnwardProcessor& p;
    OwnedArray<Component> controls;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> buttons;
    std::vector<std::unique_ptr<juce::ComboBoxParameterAttachment>> combos;
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> sliders;
    explicit Form(OnwardProcessor& processor):p(processor){}
    void paint(Graphics& g)override{g.fillAll(Colour(0xfff9f7ee));}
    template<class T>T& put(T& c,const String& id,int x,int y,int w,int h){
        addAndMakeVisible(c);c.setBounds(x,y,w,h);c.setComponentID(id);return c;
    }
    template<class T>T& make(const String& id,int x,int y,int w,int h){
        auto* c=new T();controls.add(c);return put(*c,id,x,y,w,h);
    }
    Label& label(const String& text,int x,int y,int w,int h,float size=14,bool bold=false){
        auto& l=make<Label>("",x,y,w,h);l.setFont(Style::font(size,bold));
        l.setText(text,dontSendNotification);l.setBorderSize(BorderSize<int>(0));
        return l;
    }
    TextButton& action(const char* id,const String& name,int x,int y,int w,int h){
        auto& b=make<TextButton>(id,x,y,w,h);b.setButtonText(name);return b;
    }
    TextButton& chip(const char* id,const String& name,int x,int y,int w,int h=32){
        auto& b=action(id,name,x,y,w,h);b.setClickingTogglesState(true);
        b.setTooltip(onwardPanelHelp(id));
        buttons.push_back(std::make_unique<ButtonParameterAttachment>(*p.state.getParameter(id),b,nullptr));
        return b;
    }
    ComboBox& choice(const char* id,StringArray values,int x,int y,int w,int h=32,bool primary=false){
        auto& c=make<ComboBox>(id,x,y,w,h);c.addItemList(values,1);c.setTooltip(onwardPanelHelp(id));
        if(primary)primaryChoice(c);
        combos.push_back(std::make_unique<ComboBoxParameterAttachment>(*p.state.getParameter(id),c,nullptr));
        return c;
    }
    Slider& slider(const char* id,int x,int y,int w,int h,bool linear=false,int textWidth=106){
        auto& s=make<Slider>(id,x,y,w,h);
        s.setSliderStyle(linear?Slider::LinearHorizontal:Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(linear?Slider::TextBoxRight:Slider::TextBoxBelow,false,textWidth,linear?28:24);
        s.setRotaryParameters(MathConstants<float>::pi*1.25f,MathConstants<float>::pi*2.75f,true);
        s.setMouseDragSensitivity(230);
        auto& param=*p.state.getParameter(id);
        sliders.push_back(std::make_unique<SliderParameterAttachment>(param,s,nullptr));
        s.setDoubleClickReturnValue(true,param.convertFrom0to1(param.getDefaultValue()));
        const String key(id);s.setName(param.getName(64));s.setTooltip(onwardPanelHelp(id));
        if(bipolar(key))configureBipolarSlider(s);
        else if(key=="timeMs"){
            s.setNormalisableRange(NormalisableRange<double>(onward::freeSize::minimum,onward::freeSize::maximum,
                [](double,double,double u){return onward::freeSize::atPosition(u);},
                [](double,double,double ms){return onward::freeSize::positionForMs(ms);}));
            s.textFromValueFunction=[](double v){return String(v,1)+" ms";};
            s.valueFromTextFunction=[](const String& t){return t.getDoubleValue();};
        }else if(key=="expression"){
            s.textFromValueFunction=[](double v){return v<0?String("Off"):String(roundToInt(v));};
            s.valueFromTextFunction=[](const String& t){return t.trim().equalsIgnoreCase("off")?-1.:t.getDoubleValue();};
        }else if(key=="timeNote"){
            const auto notes=StringArray::fromTokens(spec[5].choices,"|","");
            s.textFromValueFunction=[notes](double v){return notes[roundToInt(v)];};
            s.valueFromTextFunction=[notes,&s](const String& t){int n=notes.indexOf(t.trim(),true);return n<0?s.getValue():double(n);};
        }else{
            const bool db=key=="inputDb"||key=="level"||key=="freezeDb"||key=="threshold";
            const bool pct=key=="wet"||key=="balance"||key=="rampSpeed";
            const bool speed=key=="rampSpeed";
            s.textFromValueFunction=[db,pct,speed,key](double v){
                if(speed)return String(roundToInt(v*100./127.))+"%";
                const bool decimal=db||key=="bpm"||(pct&&std::abs(std::round(v)-v)>.01);
                return (decimal?String(v,1):String(roundToInt(v)))+(db?" dB":pct?"%":"");
            };
            s.valueFromTextFunction=[speed](const String& t){return t.getDoubleValue()*(speed?1.27:1.);};
        }
        s.updateText();return s;
    }
    Slider& dial(const char* id,const String& text,int x,int y,int w,int h,bool gain=false){
        const bool small=gain||h<150;
        auto& l=label(text,x,y,w,21,small?18:20.5f);l.setTooltip(onwardPanelHelp(id));
        l.setJustificationType(gain?Justification::centredLeft:Justification::centred);
        const int offset=small&&!gain?21:25;
        return slider(id,x,y+offset,w,gain?38:h-offset,gain);
    }
    void heading(const String& text,int width){
        label(text,18,10,180,30,19,true);
        action("close",String::fromUTF8("×"),width-48,10,31,28).onClick=[this]{
            if(auto* box=findParentComponentOfClass<CallOutBox>())box->dismiss();
        };
    }
};
struct RampView final:Form {
    explicit RampView(OnwardProcessor& proc):Form(proc){
        setComponentID("rampPanel");setSize(452,275);heading("RAMP",452);
        chip("rampEnabled","ENABLE",292,10,105,29);
        label("TARGETS",17,56,100,20);
        const char* ids[]={"rampSize","rampError","rampSustain","rampTexture","rampOctave"};
        const char* names[]={"SIZE","ERROR","SUSTAIN","TEXTURE","OCTAVE"};
        for(int i=0;i<5;++i)chip(ids[i],names[i],16+i*84,79,82,29);
        chip("bounce","BOUNCE",16,140,108,30);
        label("SWEEP",140,117,130,20);choice("sweep",{"Bottom","Top"},138,140,139,30);
        label("EXP POLARITY",297,117,136,20);choice("polarity",{"Normal","Reverse"},294,140,142,30);
        label("SPEED",18,184,103,26);slider("rampSpeed",116,177,320,40,true,68);
        label("EXPRESSION",18,227,104,26);slider("expression",116,220,320,40,true,68);
    }
    void paint(Graphics& g)override{Form::paint(g);g.setColour(Style::ink().withAlpha(.15f));g.drawHorizontalLine(47,16,436);}
};
struct Chips final:Form {
    explicit Chips(OnwardProcessor& proc):Form(proc){
        setComponentID("chips");setSize(520,152);
        const char* ids[]={"reverse","halfSpeed","sidechain","duck","spread","latch","kill","trails","manual","clockFollow"};
        const char* names[]={"REVERSE","1/2 SPEED","SIDECHAIN","DUCK","SPREAD","LATCH","KILL DRY","TRAILS","MANUAL","MIDI CLOCK"};
        for(int i=0;i<10;++i){
            auto& b=chip(ids[i],names[i],18+i%4*123,18+i/4*42,115,32);
            b.getProperties().set("chipCell",true);
            if(i==8)b.setTooltip(String::fromUTF8("手动抓取。点按已开启的引擎重新采样，双击关闭。"));
            if(i==9)b.setTooltip(String::fromUTF8("跟随外部 MIDI 时钟。"));
        }
        label("FREEZE LEVEL",270,102,97,32,12.8f,true);
        slider("freezeDb",362,102,142,32,true,56);
    }
};
}
