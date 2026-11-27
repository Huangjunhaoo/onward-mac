#include <CoreFoundation/CoreFoundation.h>
// Build with the production processor and a temporary preset directory.
#include "../src/Processor.cpp"
#include <stdexcept>
#include <iostream>
static void require(bool ok,const char* label){if(!ok)throw std::runtime_error(label);}
int main(int argc,char** argv){
    require(argc==2 && std::getenv("ONWARD_TEST_LIBRARY"),"isolated library required");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    std::unique_ptr<OnwardProcessor> p(static_cast<OnwardProcessor*>(createPluginFilter()));
    require(p->channel==2,"fresh install channel");
    require(p->state.getParameter("freezeOn") && p->state.getParameter("freezeDb") && !p->state.getParameter("freezeSize"),"firmware Freeze controls");
    p->prepareToPlay(48000,128);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    const juce::File imageFile{juce::String::fromUTF8(argv[1])};
    auto snapshot=[&](const juce::File& file){
        juce::FileOutputStream png(file);
        require(png.openedOk() && png.setPosition(0) && png.truncate().wasOk(),"fresh screenshot");
        require(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),png),"editor render");
        png.flush();
    };
    snapshot(imageFile);
    auto block=[&](juce::MidiMessage m){
        juce::AudioBuffer<float> io(2,128);io.clear();
        juce::MidiBuffer midi;midi.addEvent(m,37);p->processBlock(io,midi);
    };
    auto cc=[&](int number,int value,int ch=2){block(juce::MidiMessage::controllerEvent(ch,number,value));};
    auto raw=[&](const char* id){return p->state.getRawParameterValue(id)->load();};
    require(raw("error")==64 && raw("errorBlend")==64 && raw("errorType")==2 && raw("octave")==64 && raw("tempo")==1 && raw("sustain")==127,"candidate startup controls");
    std::function<juce::Component*(juce::Component&,const juce::String&)> find =
        [&](juce::Component& parent,const juce::String& id)->juce::Component* {
            for(auto* child:parent.getChildren()) {
                if(child->getComponentID()==id)return child;
                if(auto* item=find(*child,id))return item;
            }
            return nullptr;
        };
    auto findCell=[&](const char* id){return find(*editor,id);};
    auto visible=[&](juce::Component* child) {
        if(!child)return false;
        for(auto* ancestor=child;ancestor!=editor.get();ancestor=ancestor->getParentComponent())
            if(!ancestor || !ancestor->isVisible())return false;
        return editor->getLocalBounds().expanded(1).contains(editor->getLocalArea(child,child->getLocalBounds()));
    };
    auto where=[&](juce::Component* c){return editor->getLocalArea(c,c->getLocalBounds());};
    auto refresh=[] {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode,.25,false);
        juce::Timer::callPendingTimersSynchronously();
    };
    auto button=[&](const char* id){return dynamic_cast<juce::Button*>(findCell(id));};
    auto toggle=[&](juce::Button& b){b.triggerClick();refresh();};
    auto* sw=button("panelChips");auto* presets=button("panelPresets");auto* rs=button("panelRouting");
    auto* rp=button("showRamp");auto* mute=button("mute");
    auto* library=findCell("presetLibrary");
    require(visible(sw) && visible(presets) && visible(rs) && visible(mute),"four permanent toolbar controls");
    require(sw->getButtonText()=="Chips" && presets->getButtonText()=="Presets" && rs->getButtonText()=="Routing","toolbar labels");
    require(where(sw).getRight()<where(rs).getX() && where(rs).getRight()<where(presets).getX()
            && where(presets).getRight()<where(mute).getX() && where(mute).getX()-where(presets).getRight()<=12 && where(sw).getY()==where(mute).getY(),"Chips, Routing, Presets immediately before Mute");
    require(!sw->getToggleState() && !presets->getToggleState() && !rs->getToggleState() && !visible(library)
            && !visible(findCell("miso")) && !visible(findCell("setup")) && !visible(findCell("routing")),"compact on first open");
    const int playingHeight=editor->getHeight();
    toggle(*presets);
    require(editor->getHeight()==playingHeight,"opening only presets keeps the playing panel height");
    auto* drawer=findCell("presetContents");
    int presetRows=0;
    for(auto* c:drawer->getChildren()){
        require(drawer->getLocalBounds().contains(c->getBounds()),"compact preset control is fully visible");
        if(auto* row=dynamic_cast<PresetRow*>(c)){
            require(row->getHeight()>=17,"compact preset row fits name and slot number");
            ++presetRows;
        }
    }
    require(presetRows==8,"eight compact preset slots");
    snapshot(imageFile.getSiblingFile("presets-only.png"));
    toggle(*sw);toggle(*rs);
    auto* contents=findCell("presetContents");
    auto* ch=findCell("midiChannel");
    require(visible(ch) && contents->isParentOf(ch),"MIDI CH inside preset drawer");
    for(auto* c:contents->getChildren())
        if(auto* item=dynamic_cast<juce::Button*>(c))
            require(item->getButtonText()!="Left / 2" && item->getButtonText()!="Right / 1" && item->getButtonText()!="Live","no obsolete preset shortcuts");
    require(!findCell("live") && !findCell("polarity") && !p->state.getParameter("polarity") && rp->getButtonText()=="Ramp","Ramp only");
    auto* nextPage=button("nextPresetPage");auto* prevPage=button("previousPresetPage");
    require(visible(nextPage) && !prevPage->isEnabled(),"pagination starts on first page");
    toggle(*nextPage);require(prevPage->isEnabled(),"advance preset page");
    snapshot(imageFile.getSiblingFile("guide-page-two.png"));toggle(*prevPage);
    snapshot(imageFile.getSiblingFile("panel-open.png"));
    auto* sensitivity=dynamic_cast<DialCell*>(findCell("threshold"));
    auto* popup=editor->findChildWithID("hoverHelp");
    auto* tooltip=dynamic_cast<juce::TooltipWindow*>(popup);
    require(sensitivity && tooltip && sensitivity->dial.getTooltip().contains(juce::String::fromUTF8("−42 dB"))
            && sensitivity->title.getTooltip()==sensitivity->dial.getTooltip(),"Sensitivity hover help");
    for(auto id:{"rampEnabled","rampSpeed","bounce","sweep","rampSize","rampError","rampSustain","rampTexture","rampOctave"}){
        auto* cell=dynamic_cast<DialCell*>(findCell(id));
        require(cell && cell->toggle.getTooltip().isNotEmpty(),"Ramp guidance");
    }
    tooltip->displayTip(sensitivity->localPointToGlobal(sensitivity->getLocalBounds().getCentre()),sensitivity->dial.getTooltip());
    require(visible(tooltip),"tooltip rendered within editor");
    snapshot(imageFile.getSiblingFile("sensitivity.png"));tooltip->hideTip();
    toggle(*presets);
    auto* freeze=dynamic_cast<juce::Button*>(findCell("freezeOn"));
    require(freeze && raw("freezeOn")==1,"independent Freeze pedal");
    freeze->triggerClick();refresh();require(raw("freezeOn")==0 && raw("glitchOn")==1,"Freeze off leaves Glitch on");
    cc(102,1);refresh();require(freeze->getToggleState(),"CC102 restores Freeze");
    require(!findCell("freezeGrab") && !findCell("glitchGrab") &&
            !findCell("manual"),"no laboratory performance buttons");
    auto* pedal=dynamic_cast<PedalSwitch*>(freeze);require(pedal!=nullptr,"real pedal switch");
    auto gesture=[&](bool wait,bool expectedDown,bool expectedUp){
        auto point=pedal->getLocalBounds().toFloat().getCentre();
        auto time=juce::Time::getCurrentTime();
        auto make=[&](int flags){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),point,
            juce::ModifierKeys(flags),1,0,0,0,0,pedal,pedal,time,point,time,1,false);};
        pedal->mouseDown(make(juce::ModifierKeys::leftButtonModifier));
        if(wait)CFRunLoopRunInMode(kCFRunLoopDefaultMode,.40,false);
        require(p->freezeHeld==expectedDown,"lock while foot is pressed");
        pedal->mouseUp(make(0));require(p->freezeHeld==expectedUp,"lock after release");
        require(raw("freezeOn")==1 && !p->panelHeld,"hold leaves both bypass states alone");
    };
    cc(73,1);gesture(true,true,true);gesture(true,false,false);
    cc(73,0);gesture(true,true,false);
    cc(106,1);refresh();require(p->freezeHeld && !p->panelHeld,"independent Freeze lock");
    cc(106,0);refresh();require(!p->freezeHeld,"Freeze release");
    auto* gh=dynamic_cast<juce::Button*>(findCell("glitchHold"));
    auto* fh=dynamic_cast<juce::Button*>(findCell("freezeHold"));
    require(visible(gh) && visible(fh),"two HOLD buttons visible");
    auto press=[&](juce::Component& b,bool down){
        auto pt=b.getLocalBounds().toFloat().getCentre();auto t=juce::Time::getCurrentTime();
        auto event=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pt,
            juce::ModifierKeys(down ? juce::ModifierKeys::leftButtonModifier : 0),
            1,0,0,0,0,&b,&b,t,pt,t,1,false);
        if(down)b.mouseDown(event);else b.mouseUp(event);
    };
    struct Gestures : juce::AudioProcessorParameter::Listener {
        int starts=0,ends=0,moves=0;
        void parameterValueChanged(int,float)override{++moves;}
        void parameterGestureChanged(int,bool began)override{if(began)++starts;else ++ends;}
    } observedG,observedF;
    p->panelHeld.addListener(&observedG);p->freezeHeld.addListener(&observedF);
    cc(73,1);press(*gh,true);press(*gh,false);
    require(gh->getToggleState() && p->panelHeld && !p->freezeHeld,"Glitch HOLD latched alone");
    press(*fh,true);press(*fh,false);
    require(fh->getToggleState() && p->freezeHeld && p->panelHeld,"both independently latched");
    cc(105,0);refresh();require(!gh->getToggleState() && fh->getToggleState(),"MIDI releases Glitch alone");
    cc(102,0);refresh();require(!fh->isEnabled() && !fh->getToggleState() && !p->freezeHeld,"bypass releases Freeze HOLD");
    cc(102,1);cc(73,0);refresh();
    for(auto* b:{gh,fh}){
        press(*b,true);require(b->getToggleState() && (b==gh?p->panelHeld.get():p->freezeHeld.get()),"instant momentary hold");
        press(*b,false);require(!b->getToggleState() && !p->panelHeld && !p->freezeHeld,"momentary release");
    }
    cc(73,1);
    require(observedG.starts>=2 && observedG.starts==observedG.ends && observedG.moves>=2 &&
            observedF.starts>=2 && observedF.starts==observedF.ends && observedF.moves>=2,"both HOLD controls notify host gestures for Configure");
    p->panelHeld.removeListener(&observedG);p->freezeHeld.removeListener(&observedF);
    auto* size=findCell("timeMs");
    auto* mix=findCell("wet");
    auto* octave=findCell("octave");
    auto* error=findCell("error");
    auto* sustain=findCell("sustain");
    auto* texture=findCell("texture");
    require(size && mix && octave && error && sustain && texture,"six pedal knobs");
    require(size->getX()==error->getX() && mix->getX()==sustain->getX() && octave->getX()==texture->getX() &&
            size->getY()<error->getY() && size->getX()<mix->getX() && mix->getX()<octave->getX(),"pedal knob layout");
    auto* type=findCell("errorType");auto* fade=findCell("fadeType");auto* animate=findCell("animate");
    require(type && fade && animate && type->getY()>error->getY() && type->getX()<fade->getX() &&
            fade->getX()<animate->getX(),"physical toggle order");
    auto* condition=dynamic_cast<DialCell*>(type)->segments.at(1).get();
    require(condition!=nullptr,"TYPE middle stop");condition->triggerClick();refresh();
    require(raw("errorType")==1,"TYPE switch changes processor");
    auto* foot=button("glitchOn");
    require(visible(foot) && where(presets).getY()<where(mix).getY(),"toolbar above pedal");
    foot->triggerClick();refresh();require(raw("glitchOn")==0,"Glitch foot bypass");
    foot->triggerClick();refresh();require(raw("glitchOn")==1,"Glitch foot engage");
    auto* mono=button("miso");
    require(visible(mono) && !findCell("misoRight") && !findCell("stereoInput") && !mono->getToggleState(),"one MISO switch, stereo by default");
    toggle(*mono);require(raw("miso")==1 && mono->getToggleState(),"MISO on");
    auto* source=p->state.getParameter("misoRight");
    source->setValueNotifyingHost(1);refresh();
    require(mono->getTooltip().contains(juce::String::fromUTF8("输入 2")),"right input shown in hover help");
    juce::MemoryBlock rightState;p->getStateInformation(rightState);
    toggle(*mono);require(raw("miso")==0 && raw("misoRight")==1,"MISO off preserves the selected source");
    source->setValueNotifyingHost(0);
    p->setStateInformation(rightState.getData(),int(rightState.getSize()));refresh();
    require(mono->getToggleState() && raw("misoRight")==1,"right source survives recall");
    cc(71,0);refresh();require(!mono->getToggleState(),"CC71 disables MISO");
    cc(71,127);refresh();require(mono->getToggleState() && raw("misoRight")==1,"CC71 restores mono from input two");
    auto legacyInputs=juce::ValueTree::fromXml(*juce::AudioProcessor::getXmlFromBinary(rightState.getData(),int(rightState.getSize())));
    legacyInputs.removeChild(legacyInputs.getChildWithProperty("id","misoRight"),nullptr);
    juce::AudioProcessor::copyXmlToBinary(*legacyInputs.createXml(),rightState);
    p->setStateInformation(rightState.getData(),int(rightState.getSize()));refresh();
    require(mono->getToggleState() && raw("misoRight")==0,"old mono state restores input one");
    toggle(*mono);
    const auto face=editor->getBounds();
    auto* routing=findCell("routing");auto* setup=findCell("setup");auto* chips=findCell("switchesAndRamp");
    require(visible(routing) && visible(setup) && visible(chips),"all sections share one visible page");
    require(where(routing).getY()>where(foot).getBottom() && where(setup).getY()>=where(routing).getBottom()-1
            && where(setup).getX()==where(routing).getX() && where(setup).getWidth()==where(routing).getWidth()
            && where(chips).getX()>=where(routing).getRight()-1,"one left column for routing and setup, chips at right");
    for(auto id:{"tempo","bpm","tapTempo","inputDb","level","freezeDb"}){
        auto* item=findCell(id);
        require(item && visible(item) && setup->isParentOf(item) && where(setup).contains(where(item)),"all setup controls below routing");
    }
    for(auto* param:p->getParameters()){
        auto* named=dynamic_cast<juce::RangedAudioParameter*>(param);
        if(named && named->paramID!="manual" && named->paramID!="misoRight")require(visible(findCell(named->paramID.toRawUTF8())),named->paramID.toRawUTF8());
    }
    toggle(*presets);require(visible(library) && visible(chips) && visible(setup),"independent preset drawer");
    toggle(*presets);require(editor->getBounds()==face && visible(chips) && !visible(library),"same button restores previous footprint");
    editor->setSize(864,462);require(visible(routing) && visible(setup) && visible(chips) && !visible(findCell("midiChannel")),"user zoom");
    editor->setSize(face.getWidth(),face.getHeight());
    auto* speed=dynamic_cast<DialCell*>(findCell("rampSpeed"));
    auto* wet=dynamic_cast<DialCell*>(mix);
    require(speed && wet && chips->isParentOf(speed) && !chips->isParentOf(wet),"fixed slider sections");
    const auto mixBounds=where(wet),speedBounds=where(speed);
    for(auto id:{"duck","sidechain","rampTexture","rampEnabled","bounce"}){
        auto* chip=dynamic_cast<DialCell*>(findCell(id));const bool before=raw(id)>.5f;
        chip->toggle.triggerClick();refresh();require(chip->toggle.getToggleState()!=before && (raw(id)>.5f)!=before,"chip changes DSP parameter");
        require(where(speed)==speedBounds && where(wet)==mixBounds,"fixed MIX and RAMP SPEED");
        chip->toggle.triggerClick();refresh();require((raw(id)>.5f)==before,"chip restores parameter");
    }
    cc(64,127);cc(52,127);refresh();
    const auto oldWet=raw("wet"),oldSpeed=raw("rampSpeed");
    speed->dial.setValue(93,juce::sendNotificationSync);
    require(raw("rampSpeed")==93 && raw("wet")==oldWet,"speed controls ramp only");
    wet->dial.setValue(29,juce::sendNotificationSync);
    require(raw("wet")==29 && raw("rampSpeed")==93,"mix controls wet only");
    editor->setSize(864,462);
    std::vector<std::pair<juce::Component*,juce::Rectangle<int>>> fixed;
    for(auto* c:std::initializer_list<juce::Component*>{sw,presets,rs,mute,wet,gh,fh,foot,freeze})fixed.emplace_back(c,where(c));
    auto setDrawers=[&](int mask){
        if(sw->getToggleState()!=bool(mask&1))toggle(*sw);
        if(presets->getToggleState()!=bool(mask&2))toggle(*presets);
        if(rs->getToggleState()!=bool(mask&4))toggle(*rs);
    };
    for(int mask:{0,1,3,2,6,7,5,4,0}){
        setDrawers(mask);
        const int w=mask&3 ? 1152 : 692;
        const int h=(mask&4) || (mask&3)==3 ? 616 : 314;
        require(editor->getWidth()==juce::roundToInt(.75*w) && editor->getHeight()==juce::roundToInt(.75*h),"window reclaims actual space, zoom retained");
        for(auto [c,rect]:fixed)require(visible(c) && where(c)==rect,"fixed toolbar and playing controls");
        require(visible(mono)==bool(mask&1) && visible(speed)==bool(mask&1),"chips open independently");
        require(visible(library)==bool(mask&2) && visible(findCell("midiChannel"))==bool(mask&2),"presets open independently");
        require(visible(routing)==bool(mask&4) && visible(setup)==bool(mask&4),"routing and setup fold together");
        if(mask&2){
            require(where(contents)==where(library) && std::abs(where(contents).getBottom()-editor->getHeight())<=1
                    && std::abs(where(contents).getRight()-editor->getWidth())<=1,"preset fills the available lower-right corner");
            require(where(contents).getBottom()-where(findCell("savePreset")).getBottom()<=10,"save row anchored to drawer bottom");
        }
        if((mask&3)==3)require(where(library).getY()>=where(chips).getBottom()-1,"right panels never overlap");
        require(raw("wet")==29 && raw("rampSpeed")==93 && raw("rampTexture")==1 && raw("rampEnabled")==1,"folding preserves audio parameters");
    }
    setDrawers(2);
    require(editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !presets->getToggleState()
            && !visible(library) && editor->getWidth()==519,"Escape closes presets and releases column");
    setDrawers(3);toggle(*rp);
    require(visible(library) && !visible(speed) && visible(mono)
            && editor->getHeight()==juce::roundToInt(.75*(138+340)),"inner ramp fold also releases space");
    toggle(*rp);setDrawers(5);
    editor->setSize(face.getWidth(),face.getHeight());
    require(where(wet)==mixBounds && where(speed)==speedBounds,"expanded layout restores positions");
    cc(64,0);wet->dial.setValue(oldWet,juce::sendNotificationSync);
    speed->dial.setValue(oldSpeed,juce::sendNotificationSync);
    for(auto id:{"shapeRouting","effectsRouting","errorRouting"}){
        auto* group=dynamic_cast<DialCell*>(findCell(id));require(group && group->isShowing()==editor->isShowing() && group->isVisible(),"routing row");
        for(int pos:{0,2,1}){
            require(group->segments[2]->getButtonText()=="FREEZE","third destination is Freeze");
            group->segments[pos]->triggerClick();refresh();require(raw(id)==pos,"routing edit reaches processor");
        }
    }
    require(findCell("balance") && raw("balance")==50,"balanced default");
    for(unsigned i=0;i<onward::performance::settingCount;++i){
        const auto& opt=onward::performance::settings[i];int n=onward::performance::controllers[i];
        cc(n,0);require(raw(opt.id)==0,"switch off");cc(n,127);require(raw(opt.id)==opt.hi,"switch on");
        cc(n,int(opt.initial));
    }
    cc(51,0);refresh();
    require(findCell("timeMs")->isEnabled() && !findCell("timeNote")->isEnabled() && !findCell("bpm")->isEnabled(),"free size only");
    cc(22,3);require(raw("fadeType")==2,"FAST via MIDI");refresh();require(!findCell("fadeUser")->isEnabled(),"FAST ignores user control");
    cc(22,2);refresh();require(findCell("fadeUser")->isEnabled(),"USER exposes fade control");
    cc(51,127);refresh();
    require(!findCell("timeMs")->isEnabled() && findCell("timeNote")->isEnabled() && findCell("bpm")->isEnabled(),"synced size and internal BPM");
    p->receivedClockBpm=110.f;refresh();require(!findCell("bpm")->isEnabled(),"external clock owns tempo");
    cc(51,0);cc(25,64);cc(31,3);
    require(raw("balance")>49 && raw("errorRouting")==2,"legacy controls still respond to MIDI");
    cc(14,32);require(std::abs(raw("timeMs")-168.15)<.12,"CC14");
    cc(51,127);cc(53,4);require(raw("tempo")==1 && raw("timeNote")==4,"sync and notes");
    cc(17,17);cc(17,120,1);require(raw("error")==17,"MIDI channel filter");
    cc(78,1);cc(105,127);require(raw("manual")==1 && p->panelHeld,"manual and hold");
    cc(105,0);cc(78,0);require(!p->panelHeld && raw("manual")==0,"release");
    cc(103,0);cc(102,1);require(raw("glitchOn")==0,"independent bypass");
    cc(103,1);cc(17,31);
    require(onward::storeProgram(30,*p,"Timing",true),"store first preset");
    cc(17,96);require(onward::storeProgram(31,*p,"Playback",true),"store second preset");
    auto pc=[&](int number,int ch){
        block(juce::MidiMessage::programChange(ch,number));
        refresh();
    };
    cc(17,83);
    pc(30,2);require(raw("error")==31 && p->getCurrentProgram()==30,"PC30");
    pc(31,1);require(raw("error")==31,"wrong channel PC");
    pc(31,2);require(raw("error")==96 && p->getCurrentProgram()==31,"PC31");
    pc(111,2);require(raw("error")==96 && p->getCurrentProgram()==31,"empty slot retains active sound");
    pc(0,2);require(raw("error")==96 && p->session.info().pc==31,"empty PC0 keeps current slot");
    cc(17,23);require(onward::storeProgram(0,*p,"Zero",true),"save slot zero");
    cc(17,83);pc(0,2);require(raw("error")==23 && p->session.info().pc==0,"PC0 recalls slot zero");
    require(onward::storeProgram(127,*p,"Last",true),"save slot 127");
    pc(127,2);require(p->getCurrentProgram()==127 && p->session.info().name=="Last","PC127");
    cc(17,88);pc(0,2);require(raw("error")==23,"return from 127 to slot zero");
    cc(17,72);cc(111,21);refresh();require(onward::readSlot(21)!=nullptr,"local CC111 saves slot");
    cc(17,30);pc(21,2);require(raw("error")==72,"recall locally saved slot");
    pc(31,2);
    juce::MemoryBlock saved;
    p->getStateInformation(saved);
    auto xml=juce::AudioProcessor::getXmlFromBinary(saved.getData(),int(saved.getSize()));
    auto legacy=juce::ValueTree::fromXml(*xml);
    legacy.removeChild(legacy.getChildWithProperty("id","freezeOn"),nullptr);
    legacy.removeChild(legacy.getChildWithProperty("id","freezeDb"),nullptr);
    p->setStateInformation(saved.getData(),int(saved.getSize()));require(raw("freezeOn")==1,"dual state recall");
    juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(),saved);
    p->setStateInformation(saved.getData(),int(saved.getSize()));require(raw("freezeOn")==0,"old PC retains Glitch-only state");
    legacy.removeProperty("physicalBalance",nullptr);
    legacy.getChildWithProperty("id","balance").setProperty("value",40.f,nullptr);
    juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(),saved);
    p->setStateInformation(saved.getData(),int(saved.getSize()));
    require(std::abs(raw("balance")-70.f)<.001,"legacy relative balance migration");
    p->getStateInformation(saved);p->setStateInformation(saved.getData(),int(saved.getSize()));
    require(std::abs(raw("balance")-70.f)<.001,"repeated load preserves balance");
    toggle(*rp);toggle(*rs);
    editor.reset();editor.reset(p->createEditor());
    require(visible(findCell("miso")) && !visible(findCell("rampSpeed")) && !visible(findCell("setup")),
            "section visibility survives reopening this instance");
    // Recall the embedded sounds through the same MIDI entry point used onstage.
    cc(71,127);source->setValueNotifyingHost(1);
    const auto sensitivityBefore=raw("threshold");
    for(int slot=8;slot<=18;++slot){
        const auto* recipe=onward::guideRecipe(slot);
        auto data=onward::readSlot(slot);
        require(recipe && data && data->getStringAttribute("presetName")==recipe->name,"manual program exists");
        pc(slot,2);
        require(p->getCurrentProgram()==slot && p->session.info().name==recipe->name,"manual program recall");
        for(auto* item:data->getChildIterator())
            require(std::abs(raw(item->getStringAttribute("id").toRawUTF8())-item->getDoubleAttribute("value"))<.002,"named guide control reached processor");
        require(raw("miso")==1 && raw("misoRight")==1 && raw("threshold")==sensitivityBefore,"manual sounds preserve rig");
    }
    require(!onward::guideRecipe(7) && !onward::guideRecipe(19),"first page reserved");
    require(!onward::storeProgram(8,*p,"occupied",true),"new-only save protects an existing manual sound");
    juce::MemoryBlock original;
    require(onward::readSlotBytes(18,original) && onward::trashSlot(18,original) && !onward::readSlot(18),"hide an embedded slot persists");
    require(onward::storeProgram(18,*p,"personal",true) && onward::readSlot(18)->getStringAttribute("presetName")=="personal","user can reuse an emptied slot");
    require(onward::storeProgram(8,*p,"my override",onward::SlotWrite::selectedSlot),"manual slot can be overridden deliberately");
    pc(8,2);require(p->session.info().name=="my override","user program takes precedence over embedded default");
    p->getStateInformation(saved);
    auto old=juce::AudioProcessor::getXmlFromBinary(saved.getData(),int(saved.getSize()));
    auto* gone=old->createNewChildElement("PARAM");gone->setAttribute("id","polarity");gone->setAttribute("value",1);
    const auto offset=size_t(p->state.getParameter("rampSpeed")->getParameterIndex())*sizeof(float);
    const float removed=1.f;
    juce::MemoryBlock bytes;require(bytes.fromBase64Encoding(old->getStringAttribute("hsReference")),"legacy snapshot available");
    bytes.insert(&removed,sizeof(float),offset);
    old->setAttribute("hsReference",bytes.toBase64Encoding());
    old->setAttribute("panelLiveValues",bytes.toBase64Encoding());
    juce::MemoryBlock encoded;p->copyXmlToBinary(*old,encoded);
    p->setStateInformation(encoded.getData(),int(encoded.getSize()));
    juce::MemoryBlock updated;p->getStateInformation(updated);
    require(updated==saved,"old expression slot removed from reference and live snapshots without shifting settings");
    auto restored=juce::AudioProcessor::getXmlFromBinary(updated.getData(),int(updated.getSize()));
    require(restored && !restored->hasAttribute("panelLiveValues"),"obsolete panel return state omitted");
    editor.reset();
    for(int number=0;number<128;++number){
        cc(17,number);
        require(onward::storeProgram(number,*p,juce::String(number),onward::SlotWrite::selectedSlot),"write isolated test slot");
    }
    for(int number=127;number>=0;--number){
        block(juce::MidiMessage::programChange(2,number));
        juce::Timer::callPendingTimersSynchronously();
        if(p->getCurrentProgram()!=number)refresh();
        require(p->session.info().pc==number && raw("error")==number,"each PC addresses the matching slot without editor");
    }
    std::cout<<"PASS toolbar, all disclosure modes, preset fill and pagination, MIDI CH, Sensitivity tooltip, one MISO switch with both inputs, Ramp, migrated 0.2.48 snapshots, all 11 guide sounds at PC008-018, save and recall\n";
}
