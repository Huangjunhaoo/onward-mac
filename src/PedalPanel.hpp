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
    bool longPress=false, momentary=false;
    void timerCallback() override {
        stopTimer();
        if(!isDown() || !getToggleState())return;
        longPress=true;
        momentary=owner.state.getRawParameterValue("latch")->load()<.5f;
        setPanelHold(locked,momentary || !locked.get());
    }
    void clicked() override {
        if(longPress)return;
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
        longPress=false;momentary=false;
        TextButton::mouseDown(e);
        if(owner.manual->load()>.5f && e.getNumberOfClicks()==2 && getToggleState()){
            longPress=true;setPanelHold(locked,false);retrigger=false;attachment.setValueAsCompleteGesture(0.f);
        }else if(getToggleState())startTimer(300);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        stopTimer();
        if(momentary)setPanelHold(locked,false);
        TextButton::mouseUp(e);longPress=momentary=false;
    }
    ~PedalSwitch() override {stopTimer();if(momentary)setPanelHold(locked,false);}
};

class SampleHoldButton final : public juce::TextButton {
    juce::AudioParameterBool& held;
    const std::atomic<float>& power;
    const std::atomic<float>& latch;
    bool pressed=false, momentary=false;
    void buttonStateChanged() override {
        const bool down=isDown() && isEnabled();
        if(down==pressed)return;
        pressed=down;
        if(down && power.load()>.5f){
            momentary=latch.load()<.5f;
            setPanelHold(held,momentary || !held.get());
        }else if(momentary){
            setPanelHold(held,false);
            momentary=false;
        }
        setToggleState(held.get(),juce::dontSendNotification);
    }
public:
    SampleHoldButton(OnwardProcessor& p,const char* engine,const char* id,const char* label,
                     juce::AudioParameterBool& lock)
        : TextButton("HOLD"),held(lock),power(*p.state.getRawParameterValue(engine)),
          latch(*p.state.getRawParameterValue("latch")) {
        setComponentID(id);setTitle(juce::String(label)+" HOLD");
        setTriggeredOnMouseDown(true);
        getProperties().set("chip",true);
        setTooltip(juce::String("Hold the current ")+label+" sample. Latch on: click to lock or release. Latch off: hold while pressed.");
    }
    void refresh() {
        setEnabled(power.load()>.5f);
        setAlpha(isEnabled() ? 1.f : .45f);
        setToggleState(isEnabled() && held.get(),juce::dontSendNotification);
    }
    ~SampleHoldButton() override {if(momentary)setPanelHold(held,false);}
};

class SectionButton final : public juce::TextButton {
public:
    explicit SectionButton(const juce::String& name) : TextButton(name) {
        setClickingTogglesState(true);
        setTooltip("Expand or collapse "+name);
    }
    void paintButton(juce::Graphics& g,bool hover,bool down) override {
        const auto area=getLocalBounds().toFloat();
        if(hover || down){
            g.setColour(moss.withAlpha(.09f));g.fillRoundedRectangle(area,4.f);
        }
        if(hasKeyboardFocus(true)){
            g.setColour(moss);g.drawRoundedRectangle(area.reduced(1),4.f,1.5f);
        }
        const float y=area.getCentreY();
        juce::Path arrow;
        if(getToggleState())arrow.addTriangle(5,y-3,15,y-3,10,y+4);
        else arrow.addTriangle(7,y-5,7,y+5,14,y);
        g.setColour(moss);g.fillPath(arrow);
        g.setFont(juce::FontOptions(21.f,juce::Font::bold));g.setColour(ink);
        g.drawText(getButtonText(),getLocalBounds().withTrimmedLeft(23),juce::Justification::centredLeft);
    }
};
class MisoButton final : public juce::TextButton {
    bool choosingInput=false;
public:
    MisoButton() : TextButton("MISO") {}
    std::function<void()> openInputMenu;
    void mouseDown(const juce::MouseEvent& e) override {
        choosingInput=e.mods.isPopupMenu();
        if(!choosingInput)TextButton::mouseDown(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if(!choosingInput){TextButton::mouseUp(e);return;}
        choosingInput=false;
        if(openInputMenu)openInputMenu();
    }
};
class Panel final : public juce::AudioProcessorEditor, private juce::Timer {
    static constexpr int width=1152, split=692, lower=314, setupTop=490, routingBottom=616;
    static constexpr int chipsBottom=276, rampHeaderBottom=138;
    class Surface final : public juce::Component {
        void paint(juce::Graphics& g) override {
            g.fillAll(paper);
            g.setColour(juce::Colour(0xfff4f3e9));g.fillRect(split,0,width-split,getHeight());
            g.setColour(juce::Colour(0xfff8f7ee));g.fillRect(0,lower,split,getHeight()>lower ? getHeight()-lower : 0);
            g.setColour(juce::Colour(0xffb6b9a9));
            g.drawHorizontalLine(lower,0,split);
            g.drawVerticalLine(split,0,getHeight());
            g.setColour(moss.withAlpha(.25f));g.drawHorizontalLine(64,24,split-24);
        }
    };
    OnwardTheme theme;
    OnwardProcessor& owner;
    Surface board;
    juce::Component performance,modifiers,switchControls,rampControls,routing,setup,presetsLayer;
    MisoButton miso;
    SectionButton rampSection{"Ramp"};
    juce::TextButton switchesSection{"Chips"},detailsSection{"Routing"};
    PedalSwitch glitch,freeze;
    SampleHoldButton glitchHold,freezeHold;
    juce::TextButton presetsButton{"Presets"},mute{"Mute"},tap{"Tap tempo"};
    juce::Label heading,subtitle,targetLabel,modeLabel;
    juce::ComboBox channels;
    PresetDrawer drawer;
    std::unique_ptr<juce::ParameterAttachment> inputMode,monoSource;
    bool selectFirstPair=false;
    std::vector<std::unique_ptr<DialCell>> controls;
    DialCell *freeSize=nullptr,*noteSize=nullptr,*userFade=nullptr,*localBpm=nullptr;
    bool previousAlt=false,changingLayout=false;
    double panelScale=1.;
    juce::TooltipWindow hoverHelp{this,550};

    void label(juce::Component& parent,juce::Label& item,const juce::String& name,
               int x,int y,int w,int h,float size,bool bold=true) {
        parent.addAndMakeVisible(item);
        item.setText(name,juce::dontSendNotification);
        item.setFont(juce::FontOptions(size,bold ? juce::Font::bold : juce::Font::plain));
        item.setBorderSize(juce::BorderSize<int>(0));
        item.setColour(juce::Label::textColourId,ink);item.setBounds(x,y,w,h);
    }
    DialCell* place(juce::Component& parent,std::unique_ptr<DialCell> item,int x,int y,int w,int h) {
        parent.addAndMakeVisible(*item);
        item->setBounds(x,y,w,h);
        auto* result=item.get();controls.push_back(std::move(item));return result;
    }
    DialCell* cell(juce::Component& parent,size_t id,int x,int y,int w,int h=46) {
        return place(parent,std::make_unique<DialCell>(owner.state,id),x,y,w,h);
    }
    void layoutDrawers() {
        const juce::ScopedValueSetter<bool> updating(changingLayout,true);
        const bool chips=switchesSection.getToggleState(),presets=presetsButton.getToggleState();
        const bool routingOpen=detailsSection.getToggleState(),rampOpen=rampSection.getToggleState();
        const int chipsHeight=chips ? (rampOpen ? chipsBottom : rampHeaderBottom) : 0;
        const int w=chips || presets ? width : split;
        // A lone preset drawer fits beside the playing controls at their existing height.
        const int stackedHeight=chipsHeight+(chips && presets ? PresetDrawer::preferredHeight : 0);
        const int h=std::max(routingOpen ? routingBottom : lower,stackedHeight);
        modifiers.setVisible(chips);rampControls.setVisible(rampOpen);
        routing.setVisible(routingOpen);setup.setVisible(routingOpen);
        modifiers.setSize(width-split,chipsHeight);
        presetsLayer.setBounds(split,chipsHeight,width-split,h-chipsHeight);
        drawer.setBounds(presetsLayer.getLocalBounds());
        presetsLayer.setVisible(presets);
        board.setSize(w,h);
        auto* bounds=getConstrainer();
        bounds->setSizeLimits(juce::roundToInt(.66*w),juce::roundToInt(.66*h),
                              juce::roundToInt(1.6*w),juce::roundToInt(1.6*h));
        bounds->setFixedAspectRatio(double(w)/h);
        setSize(juce::roundToInt(w*panelScale),juce::roundToInt(h*panelScale));
        board.setTransform(juce::AffineTransform::scale(float(panelScale)));
    }
    void closePresetDrawer() {
        presetsButton.setToggleState(false,juce::sendNotificationSync);
    }
    void selectAuditionInputs() {
        auto* holder=juce::StandalonePluginHolder::getInstance();
        if(!holder || holder->processor.get()!=&owner)return;
        auto& manager=holder->deviceManager;
        auto* device=manager.getCurrentAudioDevice();
        if(!device || !device->isPlaying())return;
        selectFirstPair=false;owner.auditionInputsApplied=true;
        juce::BigInteger pair;pair.setRange(0,2,true);
        juce::String error;
        if(device->getActiveInputChannels()!=pair && device->getInputChannelNames().size()>=2) {
            auto setup=manager.getAudioDeviceSetup();
            setup.useDefaultInputChannels=false;setup.inputChannels=pair;
            error=manager.setAudioDeviceSetup(setup,true);
        }
        device=manager.getCurrentAudioDevice();
        if(juce::JUCEApplicationBase::getCommandLineParameterArray().contains("--inputs-1-2"))
            inputMode->setValueAsCompleteGesture(0.f);
        if(device)std::fprintf(stderr,"Onward input: device=%s channels=%s bus=%d MISO=%.0f input2Mono=%.0f status=%s\n",
            device->getName().toRawUTF8(),device->getActiveInputChannels().toString(2).toRawUTF8(),
            owner.getTotalNumInputChannels(),double(owner.state.getRawParameterValue("miso")->load()),
            double(owner.state.getRawParameterValue("misoRight")->load()),
            error.isEmpty()?"OK":error.toRawUTF8());
    }
    void timerCallback() override {
        if(selectFirstPair)selectAuditionInputs();
        const bool sync=owner.state.getRawParameterValue("tempo")->load()>.5f;
        const float external=owner.receivedClockBpm.load();
        freeSize->setEnabled(!sync);noteSize->setEnabled(sync);
        const auto hostBpm=owner.hostClockBpm.load();
        localBpm->setEnabled(sync && external<=0 && hostBpm<=0);
        userFade->setEnabled(owner.state.getRawParameterValue("fadeType")->load()==1.f);
        const auto clockText=external>0 ? "MIDI clock  "+juce::String(external,1)+" BPM"
                            : hostBpm>0 ? "Host  "+juce::String(hostBpm,1)+" BPM" : juce::String{};
        localBpm->detail.setText(sync ? clockText : juce::String{},juce::dontSendNotification);
        channels.setSelectedId(owner.channel.load()+1,juce::dontSendNotification);
        glitchHold.refresh();freezeHold.refresh();
        const bool alt=owner.altRequested.load();
        if(alt && !previousAlt && presetsLayer.isVisible())closePresetDrawer();
        previousAlt=alt;
        if(presetsLayer.isVisible())drawer.refresh();
    }
public:
    explicit Panel(OnwardProcessor& p) : AudioProcessorEditor(p),owner(p),
        glitch(p,"glitchOn","Glitch",p.panelHeld,p.grabRequested),
        freeze(p,"freezeOn","Freeze",p.freezeHeld,p.freezeGrab),
        glitchHold(p,"glitchOn","glitchHold","Glitch",p.panelHeld),
        freezeHold(p,"freezeOn","freezeHold","Freeze",p.freezeHeld),
        drawer(p,p.session,channels,[&p](int n,juce::String name){p.rememberSaved(n,name);}) {
        using namespace onward::performance;
        setLookAndFeel(&theme);
        hoverHelp.setComponentID("hoverHelp");
        addAndMakeVisible(board);
        for(auto* group:{&performance,&modifiers,&routing,&setup})board.addAndMakeVisible(*group);
        performance.setBounds(0,0,split,lower);modifiers.setBounds(split,0,width-split,chipsBottom);
        routing.setBounds(0,lower,split,setupTop-lower);setup.setBounds(0,setupTop,split,routingBottom-setupTop);
        routing.setComponentID("routing");setup.setComponentID("setup");modifiers.setComponentID("switchesAndRamp");
        modifiers.addAndMakeVisible(switchControls);modifiers.addAndMakeVisible(rampControls);
        switchControls.setBounds(0,0,width-split,86);rampControls.setBounds(0,86,width-split,190);
        auto bindSection=[this](juce::Button& button,const char* id,size_t index){
            button.setComponentID(id);button.setClickingTogglesState(true);
            auto* holder=juce::StandalonePluginHolder::getInstance();
            auto* prefs=holder && holder->processor.get()==&owner ? holder->settings.get() : nullptr;
            const bool selected=owner.expandedSections[index];
            button.setToggleState(prefs ? prefs->getBoolValue(id,selected) : selected,juce::dontSendNotification);
            button.onClick=[this,&button,prefs,id,index]{
                owner.expandedSections[index]=button.getToggleState();
                if(prefs)prefs->setValue(id,button.getToggleState());
                layoutDrawers();
                if(&button==&presetsButton && button.getToggleState())drawer.refresh();
            };
        };
        for(auto* button:{&switchesSection,&detailsSection,&presetsButton}){
            performance.addAndMakeVisible(*button);button->getProperties().set("chip",true);
        }
        bindSection(switchesSection,"panelChips",0);bindSection(rampSection,"showRamp",1);
        bindSection(detailsSection,"panelRouting",2);bindSection(presetsButton,"panelPresets",3);
        switchesSection.setBounds(366,20,61,29);
        detailsSection.setBounds(433,20,76,29);
        presetsButton.setBounds(515,20,72,29);
        modifiers.addAndMakeVisible(rampSection);rampSection.setBounds(24,98,178,32);

        label(performance,heading,JucePlugin_Name,24,11,147,46,41);
        label(performance,subtitle,"Glitch + Freeze",180,21,180,30,20,false);
        subtitle.setColour(juce::Label::textColourId,moss);
        performance.addAndMakeVisible(mute);mute.setComponentID("mute");mute.setBounds(598,20,69,29);
        mute.setClickingTogglesState(true);mute.setToggleState(p.outputMuted.load(),juce::dontSendNotification);
        mute.onClick=[this]{owner.outputMuted=mute.getToggleState();};

        freeSize=cell(performance,4,24,79,116);noteSize=cell(performance,5,145,79,78);
        freeSize->title.setText("SIZE (ms)",juce::dontSendNotification);
        noteSize->title.setText("SIZE (note)",juce::dontSendNotification);
        freeSize->dial.setTextBoxStyle(juce::Slider::TextBoxRight,false,45,22);
        freeSize->dial.setNumDecimalPlacesToDisplay(1);
        freeSize->dial.setNormalisableRange(juce::NormalisableRange<double>(onward::freeSize::minimum,onward::freeSize::maximum,
            [](double,double,double pos){return onward::freeSize::atPosition(pos);},
            [](double,double,double ms){return onward::freeSize::positionForMs(ms);}));
        freeSize->dial.textFromValueFunction=[](double value){return juce::String(value,1);};
        freeSize->dial.updateText();
        cell(performance,0,242,79,208);
        cell(performance,12,460,79,208);
        cell(performance,16,24,138,208);cell(performance,9,242,138,208);cell(performance,13,460,138,208);
        cell(performance,17,24,196,208);cell(performance,10,242,196,208);cell(performance,14,460,196,208);
        for(auto* button:std::initializer_list<juce::Button*>{&glitch,&glitchHold,&freeze,&freezeHold})
            performance.addAndMakeVisible(*button);
        glitch.setBounds(27,260,131,33);glitchHold.setBounds(164,260,65,33);
        freeze.setBounds(463,260,131,33);freezeHold.setBounds(600,260,65,33);
        switchControls.addAndMakeVisible(miso);
        miso.setComponentID("miso");miso.setTitle("MISO");
        miso.setClickingTogglesState(true);miso.getProperties().set("chip",true);
        miso.setBounds(24,16,83,28);
        auto& mono=*p.state.getParameter("miso");
        auto& second=*p.state.getParameter("misoRight");
        auto reflectInput=[this,&mono,&second](float){
            miso.setToggleState(mono.getValue()>.5f,juce::dontSendNotification);
            const auto input=second.getValue()>.5f ? "2" : "1";
            miso.setTooltip(juce::String::fromUTF8("开启：单声道输入、立体声输出。关闭：左右输入分别处理。双输入时取输入 ")
                            +input+juce::String::fromUTF8("，右键可选 1 或 2。单声道轨使用轨道输入。"));
        };
        inputMode=std::make_unique<juce::ParameterAttachment>(mono,reflectInput,nullptr);
        monoSource=std::make_unique<juce::ParameterAttachment>(second,reflectInput,nullptr);
        miso.onClick=[this]{inputMode->setValueAsCompleteGesture(miso.getToggleState()?1.f:0.f);};
        miso.openInputMenu=[this,&second]{
            juce::PopupMenu menu;
            const bool usesRight=second.getValue()>.5f;
            const bool stereoBus=owner.getTotalNumInputChannels()>1;
            menu.addItem(1,juce::String::fromUTF8("输入 1"),stereoBus,!usesRight || !stereoBus);
            menu.addItem(2,juce::String::fromUTF8("输入 2"),stereoBus,usesRight && stereoBus);
            auto safe=juce::Component::SafePointer<Panel>(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&miso),
                [safe](int choice){if(safe && (choice==1 || choice==2))safe->monoSource->setValueAsCompleteGesture(choice==2?1.f:0.f);});
        };
        inputMode->sendInitialUpdate();
        auto chip=[this](juce::Component& parent,size_t id,int x,int y,int w,const char* caption) {
            auto* item=cell(parent,id,x,y,w,28);
            item->toggle.setButtonText(caption);return item;
        };
        chip(switchControls,27,113,16,94,"Spread");chip(switchControls,count+latch,213,16,62,"Latch");
        chip(switchControls,26,281,16,65,"Reverse");chip(switchControls,6,24,51,83,"1/2 Speed");
        chip(switchControls,count+sidechain,113,51,94,"Sidechain");
        chip(switchControls,count+duck,213,51,62,"Duck");
        chip(switchControls,count+trails,281,51,65,"Trails");chip(switchControls,24,352,51,83,"Kill Dry");

        chip(rampControls,count+ramp,327,14,108,"Ramp enable");
        label(rampControls,targetLabel,"Targets",24,56,53,28,13,false);
        label(rampControls,modeLabel,"Options",24,91,53,28,13,false);
        chip(rampControls,count+size,80,56,55,"Size");chip(rampControls,count+error,141,56,55,"Error");
        chip(rampControls,count+sustain,202,56,73,"Sustain");chip(rampControls,count+texture,281,56,74,"Texture");
        chip(rampControls,count+octave,361,56,74,"Octave");
        chip(rampControls,count+bounce,80,91,87,"Bounce");
        chip(rampControls,count+sweep,173,91,110,"Sweep top");
        cell(rampControls,count+speed,24,129,411,48);

        cell(routing,21,24,15,238);cell(routing,19,24,67,238);cell(routing,20,24,119,238);
        auto* balance=cell(routing,1,279,15,189);
        balance->detail.setText("Glitch / Freeze",juce::dontSendNotification);
        cell(routing,count+depth,480,15,187);
        cell(routing,18,279,67,189);cell(routing,15,480,67,187);
        cell(routing,8,279,119,189);userFade=cell(routing,11,480,119,187);

        cell(setup,22,24,7,238)->title.setText("CLOCK MODE",juce::dontSendNotification);
        setup.addAndMakeVisible(tap);tap.setComponentID("tapTempo");tap.setBounds(483,26,181,26);
        tap.onClick=[this]{owner.tapTempo();};
        localBpm=cell(setup,23,279,7,189);
        place(setup,std::make_unique<DialCell>(p.state,ParamSpec{"inputDb","INPUT dB",-36,12,.1,0,""}),24,62,238,46);
        cell(setup,25,279,62,189)->title.setText("OUTPUT dB",juce::dontSendNotification);
        place(setup,std::make_unique<DialCell>(p.state,ParamSpec{"freezeDb","FREEZE LEVEL dB",-36,0,.1,-6,""}),480,62,187,46);
        channels.setComponentID("midiChannel");channels.setTitle("MIDI input channel");
        channels.addItem("All",1);for(int i=1;i<=16;++i)channels.addItem(juce::String(i),i+1);
        channels.onChange=[this]{
            const int channel=channels.getSelectedId()-1;
            if(owner.wrapperType!=juce::AudioProcessor::wrapperType_Standalone || onward::storeChannel(channel))
                owner.channel.store(channel);
            else channels.setSelectedId(owner.channel.load()+1,juce::dontSendNotification);
        };

        board.addChildComponent(presetsLayer);presetsLayer.setComponentID("presetLibrary");
        presetsLayer.addAndMakeVisible(drawer);
        switchesSection.setTooltip(juce::String::fromUTF8("展开或收起输入、演奏开关和 Ramp。"));
        detailsSection.setTooltip(juce::String::fromUTF8("展开或收起引擎分配、时钟、电平和 MIDI 设置。"));
        presetsButton.setTooltip(juce::String::fromUTF8("展开或收起预设列表。"));
        rampSection.setTooltip(juce::String::fromUTF8("展开或收起自动扫动参数。折叠后 Ramp 继续运行。"));
        mute.setTooltip(juce::String::fromUTF8("静音总输出。再次点击恢复声音。"));
        for(auto* foot:{&glitch,&freeze})foot->setTooltip(juce::String::fromUTF8("点按开关该引擎，长按锁住当前声音。"));
        for(auto* hold:{&glitchHold,&freezeHold})hold->setTooltip(juce::String::fromUTF8("锁住该引擎当前的声音。Latch 开启时点按切换；关闭时松开即释放。"));
        tap.setTooltip(juce::String::fromUTF8("连续点击设定速度。"));
        channels.setTooltip(juce::String::fromUTF8("选择接收控制消息的 MIDI 通道。All 接收全部通道。"));
        setResizable(true,false);
        if(const auto* display=juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()){
            const auto area=display->userArea;
            panelScale=std::min({1.,(area.getWidth()-32.)/width,(area.getHeight()-76.)/(chipsBottom+PresetDrawer::preferredHeight)});
        }
        layoutDrawers();
        if(!owner.auditionInputsApplied && owner.wrapperType==juce::AudioProcessor::wrapperType_Standalone){
            const auto args=juce::JUCEApplicationBase::getCommandLineParameterArray();
            selectFirstPair=args.contains("--inputs-1-2") || args.contains("--use-input-pair");
        }
        startTimerHz(15);timerCallback();
    }
    ~Panel() override {stopTimer();setLookAndFeel(nullptr);}
    bool keyPressed(const juce::KeyPress& key) override {
        if(key==juce::KeyPress::escapeKey && presetsLayer.isVisible()){closePresetDrawer();return true;}
        return AudioProcessorEditor::keyPressed(key);
    }
    void paint(juce::Graphics& g) override {g.fillAll(paper);}
    void resized() override {
        if(changingLayout || board.getWidth()==0 || board.getHeight()==0)return;
        panelScale=std::min(double(getWidth())/board.getWidth(),double(getHeight())/board.getHeight());
        board.setTransform(juce::AffineTransform::scale(float(panelScale)));
    }
};
