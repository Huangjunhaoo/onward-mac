#pragma once

static void setPanelHold(juce::AudioParameterBool& parameter,bool held){
    if(parameter.get()==held)return;
    parameter.beginChangeGesture();
    parameter=held;
    parameter.endChangeGesture();
}

class PedalSwitch final : public juce::TextButton, private juce::Timer {
    OnwardProcessor& owner;
    juce::RangedAudioParameter& power;
    juce::AudioParameterBool& locked;
    std::atomic<bool>& retrigger;
    juce::ParameterAttachment attachment;
    static constexpr int holdMs=300;
    bool longPress=false, momentary=false;
    bool tracking=false;
    unsigned started=0;
    int clicksInState=0;
    bool stale()const noexcept{return tracking && started!=owner.gestureVersion();}
    void timerCallback() override {
        stopTimer();
        if(stale())return;
        owner.publishControls();
        if(owner.tapMode.load() || !isDown() || !getToggleState())return;
        // A HOLD uses this press even when the system still counts a double-click.
        clicksInState=0;
        longPress=true;
        momentary=owner.state.getRawParameterValue("latch")->load()<.5f;
        setPanelHold(locked,momentary || !locked.get());
    }
    void clicked() override {
        if(stale())return;
        owner.publishControls();
        if(longPress)return;
        if(owner.tapMode.load()){
            if(getComponentID()=="glitchOn")owner.tapTempo();
            else owner.tapMode=false;
            return;
        }
        if(owner.manual->load()>.5f && getToggleState()){
            retrigger.store(true);return;
        }
        if(getToggleState())setPanelHold(locked,false);
        attachment.setValueAsCompleteGesture(getToggleState()?0.f:1.f);
        if(owner.manual->load()>.5f && getToggleState())retrigger=true;
    }
public:
    PedalSwitch(OnwardProcessor& p,const char* id,const char* label,juce::AudioParameterBool& hold,std::atomic<bool>& grab)
        : TextButton(label),owner(p),power(*p.state.getParameter(id)),locked(hold),retrigger(grab),
          attachment(power,[this](float value){setToggleState(value>.5f,juce::dontSendNotification);},nullptr) {
        setComponentID(id);setTooltip("Tap to engage or bypass. Hold to lock the current sample.");
        attachment.sendInitialUpdate();
    }
    void mouseDown(const juce::MouseEvent& e) override {
        owner.publishControls();
        // JUCE counts clicks on the window, even across a full state restore.
        // A tap tempo command or an automatic-mode toggle cannot start
        // a pair of manual presses, even at the same screen position.
        const auto version=owner.gestureVersion();
        const bool manualPress=!owner.tapMode.load() && owner.manual->load()>.5f;
        if(!manualPress)clicksInState=0;
        else if(started!=version)clicksInState=1;
        else clicksInState=juce::jlimit(1, clicksInState+1, e.getNumberOfClicks());
        started=version;tracking=true;
        longPress=false;momentary=false;
        TextButton::mouseDown(e);
        if(owner.tapMode.load())return;
        if(owner.manual->load()>.5f && clicksInState==2 && getToggleState()){
            longPress=true;setPanelHold(locked,false);retrigger=false;attachment.setValueAsCompleteGesture(0.f);
        }else if(getToggleState())startTimer(holdMs);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        // A queued release can reach the editor before the timer callback.
        // Use the event timestamps once, while the button is still down.
        if(isTimerRunning() && e.getLengthOfMousePress()>=holdMs)timerCallback();
        else stopTimer();
        if(momentary&&!stale())setPanelHold(locked,false);
        TextButton::mouseUp(e);longPress=momentary=tracking=false;
    }
    ~PedalSwitch() override {stopTimer();if(momentary&&!stale())setPanelHold(locked,false);}
};

class SampleHoldButton final : public juce::TextButton {
    OnwardProcessor& owner;
    juce::AudioParameterBool& held;
    const std::atomic<float>& power;
    const std::atomic<float>& latch;
    bool pressed=false, momentary=false;
    unsigned started=0;
    void buttonStateChanged() override {
        const bool down=isDown() && isEnabled();
        if(down==pressed)return;
        pressed=down;owner.publishControls();
        if(down && power.load()>.5f){
            started=owner.gestureVersion();
            momentary=latch.load()<.5f;
            setPanelHold(held,momentary || !held.get());
        }else if(momentary){
            if(started==owner.gestureVersion())setPanelHold(held,false);
            momentary=false;
        }
        setToggleState(held.get(),juce::dontSendNotification);
    }
public:
    SampleHoldButton(OnwardProcessor& p,const char* engine,const char* id,const char* label,
                     juce::AudioParameterBool& lock)
        : TextButton("HOLD"),owner(p),held(lock),power(*p.state.getRawParameterValue(engine)),
          latch(*p.state.getRawParameterValue("latch")) {
        setComponentID(id);setTitle(juce::String(label)+" HOLD");
        setTriggeredOnMouseDown(true);
        getProperties().set("chip",true);
        setTooltip(juce::String("Hold the current ")+label+" sample. Latch on: click to lock or release. Latch off: hold while pressed.");
    }
    void refresh() {
        setEnabled(power.load()>.5f);
        setAlpha(isEnabled() ? 1.f : .85f);
        setToggleState(isEnabled() && held.get(),juce::dontSendNotification);
    }
    ~SampleHoldButton() override {if(momentary&&started==owner.gestureVersion())setPanelHold(held,false);}
};

#include "B18.hpp"
class Panel final:public juce::AudioProcessorEditor,private juce::Timer {
    ui::CompactStyle style;
    OnwardProcessor& owner;
    ui::Board board;
    ui::Bar bar;
    ui::RampView ramp;
    ui::Chips chips;
    ui::Connections io;
    PedalSwitch glitch,freeze;
    SampleHoldButton glitchHold,freezeHold;
    juce::TextButton *ioMenu=nullptr,*rampMenu=nullptr,*chipsMenu=nullptr;
    juce::Label* status=nullptr;
    juce::TooltipWindow hint{this,550};
    std::unique_ptr<juce::CallOutBox> popup;
    juce::Component* current=nullptr;
    bool previousAlt=false;
    void open(juce::TextButton& trigger,juce::Component& content){
        hint.hideTip();
        if(popup&&popup->isVisible()&&current==&content){popup->dismiss();return;}
        popup.reset();
        if(&content==&io)io.scan();
        current=&content;
        popup=std::make_unique<juce::CallOutBox>(content,getLocalArea(&trigger,trigger.getLocalBounds()),this);
        popup->setLookAndFeel(&style);
        popup->setDismissalMouseClicksAreAlwaysConsumed(true);
        popup->enterModalState(true,nullptr,false);
        trigger.setToggleState(true,juce::dontSendNotification);
    }
    void timerCallback()override{
        using namespace juce;
        bar.update();glitchHold.refresh();freezeHold.refresh();
        board.refresh();
        for(auto* trigger:{chipsMenu,rampMenu,ioMenu}){
            auto* view=trigger==chipsMenu?static_cast<Component*>(&chips):trigger==ioMenu?static_cast<Component*>(&io):static_cast<Component*>(&ramp);
            trigger->setToggleState(popup&&popup->isVisible()&&current==view,dontSendNotification);
        }
        auto text=owner.fault.load()?String("AUDIO STOPPED"):owner.outputMuted.load()?String("MUTED"):
            owner.manual->load()>.5f?String("MANUAL"):String{};
        status->setText(text,dontSendNotification);
        const bool alt=owner.altRequested.load();
        if(alt&&!previousAlt&&isShowing()&&(!popup||!popup->isVisible()))open(*chipsMenu,chips);
        if(!alt&&previousAlt&&popup&&current==&chips)popup->dismiss();
        previousAlt=alt;
        if(popup&&popup->isVisible()){
            if(current==&io)io.update();
        }
    }
    void nativeChrome(){
        auto* window=findParentComponentOfClass<juce::StandaloneFilterWindow>();
        if(!window||window->getAudioProcessor()!=&owner)return;
        auto* content=window->getContentComponent();
        const auto size=content->getLocalBounds();
        window->setUsingNativeTitleBar(true);
        for(auto* child:window->getChildren())if(auto* b=dynamic_cast<juce::TextButton*>(child))
            if(b->getButtonText()=="Options")b->setVisible(false);
        window->setContentComponentSize(size.getWidth(),size.getHeight());
    }
public:
    explicit Panel(OnwardProcessor& p):AudioProcessorEditor(p),owner(p),board(p),bar(p),ramp(p),chips(p),io(p),
        glitch(p,"glitchOn","ON",p.panelHeld,p.grabRequested),
        freeze(p,"freezeOn","ON",p.freezeHeld,p.freezeGrab),
        glitchHold(p,"glitchOn","glitchHold","Glitch",p.panelHeld),
        freezeHold(p,"freezeOn","freezeHold","Freeze",p.freezeHeld){
        using namespace juce;
        setLookAndFeel(&style);hint.setLookAndFeel(&style);hint.setOpaque(false);
        setWantsKeyboardFocus(true);addAndMakeVisible(board);
        for(Component* c:std::initializer_list<Component*>{&io,&ramp,&chips}){
            c->setLookAndFeel(&style);addChildComponent(c);
        }
        board.setup();
        board.put(bar,"presetBar",0,52,ui::Board::w,27);
        chipsMenu=&board.action("showChips","CHIPS",492,8,76,28);
        rampMenu=&board.action("showRamp","RAMP",580,8,76,28);
        ioMenu=&board.action("io","I/O",671,8,81,28);
        for(auto* b:{chipsMenu,rampMenu,ioMenu})b->getProperties().set("topMenu",true);
        chipsMenu->onClick=[this]{open(*chipsMenu,chips);};
        rampMenu->onClick=[this]{open(*rampMenu,ramp);};
        ioMenu->onClick=[this]{open(*ioMenu,io);};
        status=&board.label("",327,8,155,28,12.5f,true);status->setJustificationType(Justification::centredRight);
        board.put(glitch,"glitchOn",91,423,71,28);board.put(glitchHold,"glitchHold",170,425,56,24);
        board.put(freeze,"freezeOn",315,423,71,28);board.put(freezeHold,"freezeHold",394,425,56,24);
        for(TextButton* b:std::initializer_list<TextButton*>{&glitch,&freeze,&glitchHold,&freezeHold})
            b->getProperties().set("compact",true);
        for(auto* b:{&glitch,&freeze})b->setTooltip(String::fromUTF8("点按开关，长按锁定。手动模式下点按重新采样，双击关闭。"));
        for(auto* b:{&glitchHold,&freezeHold})b->setTooltip(onwardPanelHelp("latch"));
        setResizable(true,false);
        setResizeLimits(ui::Board::w,ui::Board::h,2*ui::Board::w,2*ui::Board::h);
        getConstrainer()->setFixedAspectRatio(double(ui::Board::w)/ui::Board::h);
        setSize(ui::Board::w,ui::Board::h);timerCallback();startTimerHz(25);
        if(p.wrapperType==AudioProcessor::wrapperType_Standalone)
            MessageManager::callAsync([safe=Component::SafePointer<Panel>(this)]{if(safe)safe->nativeChrome();});
    }
    ~Panel()override{
        stopTimer();popup.reset();hint.setLookAndFeel(nullptr);
        for(juce::Component* c:std::initializer_list<juce::Component*>{&io,&ramp,&chips})c->setLookAndFeel(nullptr);
        setLookAndFeel(nullptr);
    }
    bool keyPressed(const juce::KeyPress& key)override{
        auto* focus=juce::Component::getCurrentlyFocusedComponent();
        if(!key.getModifiers().isAnyModifierKeyDown()&&!dynamic_cast<juce::TextEditor*>(focus)){
            const auto k=key.getKeyCode();
            if(k=='Z'||k=='X'){(k=='Z'?glitch:freeze).triggerClick();return true;}
        }
        return AudioProcessorEditor::keyPressed(key);
    }
    void paint(juce::Graphics& g)override{g.fillAll(ui::Style::paper());}
    void resized()override{
        board.setTransform(juce::AffineTransform::scale(float(getWidth())/ui::Board::w));
        if(popup&&popup->isVisible())popup->dismiss();
    }
};
