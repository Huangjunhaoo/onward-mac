#pragma once
// Native controls stay sharp at any host display scale.
namespace hardware {
using onwardPalette::charcoal;
using onwardPalette::cream;
using onwardPalette::warm;
inline void disc(juce::Graphics& g,float x,float y,float r,juce::Colour a,juce::Colour b){
    g.setGradientFill(juce::ColourGradient(a,x-r,y-r,b,x+r,y+r,false));g.fillEllipse(x-r,y-r,2*r,2*r);
}
inline void bezel(juce::Graphics&g,float x,float y,float r){
    juce::ColourGradient metal(juce::Colour(0xff484643),x-r,y-r,juce::Colour(0xff6c6862),x+r,y+r,false);
    metal.addColour(.14,juce::Colour(0xffebe9df));metal.addColour(.33,juce::Colour(0xff77736e));
    metal.addColour(.49,juce::Colour(0xfff6f5ee));metal.addColour(.62,juce::Colour(0xff524f4b));metal.addColour(.86,juce::Colour(0xffe2ded5));
    g.setGradientFill(metal);g.fillEllipse(x-r,y-r,r*2,r*2);
}
inline void hex(juce::Graphics&g,float x,float y,float r){
    juce::Path p;p.addPolygon({x,y},6,r,juce::MathConstants<float>::pi/6);
    g.setGradientFill(juce::ColourGradient(cream,x-r,y-r,charcoal,x+r,y+r,false));g.fillPath(p);
    g.setColour(charcoal);g.strokePath(p,juce::PathStrokeType(1));
}
class KnobSkin final:public juce::LookAndFeel_V4{
public:
    void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float lo,float hi,juce::Slider& slider) override {
        const float cx=x+w*.5f,cy=y+h*.5f,r=std::min(w,h)*.399f;
        auto point=[&](float angle,float radius){
            return juce::Point<float>(cx+std::sin(angle)*radius,cy-std::cos(angle)*radius);
        };
        for(int i=0;i<=10;++i){
            const float a=lo+(hi-lo)*i/10.f;
            const bool major=i%5==0;
            g.setColour(charcoal.withAlpha(major?.75f:.43f));
            g.drawLine({point(a,r+3.1f),point(a,r+(major?6.4f:4.9f))},major?1.25f:1.f);
        }
        for(int i=4;i>=1;--i){
            g.setColour(juce::Colours::black.withAlpha(.065f));
            g.fillEllipse(cx-r-1+i*.32f,cy-r+i*.85f,2*r+2,2*r+2);
        }
        disc(g,cx,cy,r,juce::Colour(0xff272723),juce::Colour(0xff56544e));
        disc(g,cx,cy-1,r-1.8f,juce::Colour(0xfff6f1df),juce::Colour(0xff706d62));
        disc(g,cx,cy-1,r-4.f,juce::Colour(0xff77766e),juce::Colour(0xffd0ccbd));
        for(int i=0;i<72;++i){
            const float a=i*juce::MathConstants<float>::twoPi/72.f;
            g.setColour((i%2==0?cream:charcoal).withAlpha(.37f));
            g.drawLine({point(a,r-3.8f),point(a,r-1.8f)},.9f);
        }
        const float face=r-6.f;
        juce::ColourGradient metal(juce::Colour(0xffeae6d9),cx-face,cy-face,
                                   juce::Colour(0xff86857c),cx+face,cy+face,false);
        metal.addColour(.46,juce::Colour(0xffc6c3b8));
        metal.addColour(.72,juce::Colour(0xffb4b0a4));
        g.setGradientFill(metal);g.fillEllipse(cx-face,cy-face-1,face*2,face*2);
        for(float radius=3;radius<face;radius+=2.f){
            g.setColour(juce::Colours::white.withAlpha(.11f));
            g.drawEllipse(cx-radius,cy-1-radius,radius*2,radius*2,.45f);
        }
        const float a=lo+pos*(hi-lo);
        auto slot=juce::Line<float>(point(a,r*.27f),point(a,r*.90f));
        g.setColour(juce::Colour(0xff494841));g.drawLine(slot,4.f);
        g.setColour(juce::Colour(0xfffaf7e7));g.drawLine(slot,2.f);
        if(slider.hasKeyboardFocus(false)){
            g.setColour(juce::Colour(0xff785522));g.drawEllipse(cx-r-2,cy-r-2,2*r+4,2*r+4,1.5f);
        }
    }
};
class Knob final:public juce::Slider{
    KnobSkin skin;
    std::unique_ptr<APVTS::SliderAttachment> binding;
public:
    Knob(APVTS& s,const char* id,bool physicalSize=false){
        setComponentID(id);setTitle(s.getParameter(id)->getName(80));
        setSliderStyle(RotaryHorizontalVerticalDrag);setRotaryParameters(juce::MathConstants<float>::pi*1.2f,juce::MathConstants<float>::pi*2.8f,true);
        setLookAndFeel(&skin);setTextBoxStyle(NoTextBox,false,0,0);setScrollWheelEnabled(false);
        binding=std::make_unique<APVTS::SliderAttachment>(s,id,*this);
        if(physicalSize){
            setNormalisableRange(juce::NormalisableRange<double>(onward::freeSize::minimum,onward::freeSize::maximum,
                [](double,double,double position){return onward::freeSize::atPosition(position);},
                [](double,double,double ms){return onward::freeSize::positionForMs(ms);}));
        }
        else if(bipolar(id))configureBipolarSlider(*this);
    }
    ~Knob()override{setLookAndFeel(nullptr);}
};
class Foot final:public juce::TextButton, private juce::Timer{
    std::unique_ptr<APVTS::ButtonAttachment> binding;
public:
    std::function<void(bool)> onHold;
    bool held=false;
    void timerCallback() override {
        stopTimer();
        if(isDown() && getToggleState() && onHold){held=true;onHold(true);}
    }
    void mouseDown(const juce::MouseEvent& e)override {
        juce::TextButton::mouseDown(e);
        if(onHold && getToggleState())startTimer(270);
    }
    void mouseUp(const juce::MouseEvent& e)override {
        stopTimer();
        if(held){held=false;onHold(false);setState(buttonNormal);}
        juce::TextButton::mouseUp(e);
    }
    ~Foot() override {if(held && onHold)onHold(false);}
    Foot(APVTS&s,const char*id,const char*name):TextButton(name){
        setComponentID(id);setTitle(name);setClickingTogglesState(true);
        binding=std::make_unique<APVTS::ButtonAttachment>(s,id,*this);
    }
    void paintButton(juce::Graphics& g,bool over,bool down)override{
        float cx=getWidth()*.5f,cy=getHeight()*.5f,r=std::min(getWidth(),getHeight())*.40f;
        g.setColour(juce::Colours::black.withAlpha(.38f));g.fillEllipse(cx-r+2,cy-r+3,2*r+2,2*r+1);
        hex(g,cx,cy,r*1.14f);bezel(g,cx,cy,r);
        disc(g,cx,cy,r*.84f,charcoal,cream);bezel(g,cx,cy,r*.77f);disc(g,cx,cy+(down?1:0),r*.69f,juce::Colour(over?0xffa59f96:0xff8f8982),juce::Colour(0xff69665f));
    }
    bool hitTest(int x,int y)override{return juce::Point<float>(float(x),float(y)).getDistanceFrom(getLocalBounds().toFloat().getCentre())<getHeight()*.50f;}
};
class PresetLever final:public juce::TextButton{
public:
    PresetLever():TextButton("Presets"){}
    void paintButton(juce::Graphics&g,bool over,bool down)override{
        float x=getWidth()*.5f,y=getHeight()*.55f;hex(g,x,y,15);
        bezel(g,x,y,11);disc(g,x,y,8,charcoal,juce::Colours::black);
        float tip=y-(down?1.f:5.f);g.setColour(cream);g.drawLine(x,y,x,tip,7);
        disc(g,x,tip,5.7f,over?juce::Colours::white:cream,charcoal);
    }
};
class Lever final:public juce::Component{
    std::array<juce::TextButton,3> stops;
    int position=1;std::unique_ptr<juce::ParameterAttachment> binding;
public:
    Lever(APVTS& s,const char*id,juce::StringArray names){
        setComponentID(id);
        for(int i=0;i<3;++i){
            auto&b=stops[i];addAndMakeVisible(b);b.setButtonText(names[i]);b.setTitle(s.getParameter(id)->getName(80)+" "+names[i]);b.setAlpha(0);
            b.onClick=[this,i]{binding->setValueAsCompleteGesture(float(i));};
        }
        binding=std::make_unique<juce::ParameterAttachment>(*s.getParameter(id),[this](float v){position=int(v);repaint();},nullptr);binding->sendInitialUpdate();
    }
    void resized()override{for(int i=0;i<3;++i)stops[i].setBounds(i*getWidth()/3,0,getWidth()/3,getHeight());}
    void paint(juce::Graphics&g)override{
        float x=getWidth()*.5f,y=18;hex(g,x,y,15);disc(g,x,y,11,charcoal,cream);disc(g,x,y,8.6f,charcoal,juce::Colour(0xff5c5851));
        float offset=(position-1)*9.f;g.setColour(cream);g.drawLine(x,y,x+offset,y-3,6);disc(g,x+offset,y-3,5,cream,charcoal);
        for(int i=0;i<3;++i){g.setColour(i==position?charcoal:juce::Colour(0xffa6a094));g.fillEllipse(x+(i-1)*22-2,35,4,4);}
    }
};
}
