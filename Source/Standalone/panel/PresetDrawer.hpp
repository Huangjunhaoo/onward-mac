#pragma once
#include "ProgramSlots.hpp"
#include "PresetSession.hpp"

class PresetRow final : public juce::TextButton {
    int number=0;
    bool occupied=false;
    juce::String sound;
    bool popupGesture=false;
public:
    std::function<void(int)> contextMenu;
    void mouseDown(const juce::MouseEvent& event) override {
        popupGesture=event.mods.isPopupMenu();
        if(popupGesture){if(occupied && contextMenu)contextMenu(number);return;}
        TextButton::mouseDown(event);
    }
    void mouseUp(const juce::MouseEvent& event) override {
        if(popupGesture){popupGesture=false;return;}
        TextButton::mouseUp(event);
    }
    void showSlot(int pc, bool filled, juce::String text) {
        number=pc; occupied=filled; sound=std::move(text);
        setButtonText(onward::programLabel(pc)+" "+(filled?sound:"+"));
        setTitle(onward::programLabel(pc));
        repaint();
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        auto area=getLocalBounds();
        const bool active=getToggleState();
        g.setColour((active?onwardPalette::amber:(over||down)?onwardPalette::cream.darker(.08f):onwardPalette::cream));
        g.fillRoundedRectangle(area.toFloat(),4);
        if(active){g.setColour(onwardPalette::charcoal);g.fillRect(0,5,3,getHeight()-10);}
        area.reduce(9,0);
        g.setColour(onwardPalette::charcoal.withAlpha(.8f));g.setFont(juce::FontOptions(11));
        g.drawText(juce::String(number).paddedLeft('0',3),area.removeFromLeft(34),juce::Justification::centredLeft);
        g.setColour(onwardPalette::charcoal);g.setFont(juce::FontOptions(14,active?juce::Font::bold:juce::Font::plain));
        g.drawText(occupied?(sound.isEmpty()?(number==0?"Default":"Preset "+juce::String(number)):sound):(number==0?"Default":"+"),area,occupied?juce::Justification::centredLeft:juce::Justification::centredRight);
    }
};

class PresetDrawer final : public juce::Component {
    juce::AudioProcessor& processor;
    PresetSession& session;
    std::function<bool(int,juce::String)> saved;
    juce::Label title,pageLabel,notice,channelLabel;
    juce::ComboBox& midiChannel;
    juce::TextButton previous{"<"},next{">"},load{"Load Selected Slot"},saveSelected{"Save to Selected Slot"};
    juce::TextEditor name;
    juce::TextButton importButton{"Import copy"};
    std::unique_ptr<juce::FileChooser> chooser;
    void choosePreset(){
        chooser=std::make_unique<juce::FileChooser>("Open an Onward preset",juce::File{},"*.filterstate");
        auto self=juce::Component::SafePointer<PresetDrawer>(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[self](const juce::FileChooser& fc){
            if(!self)return;
            auto f=fc.getResult();if(f==juce::File{})return;
            bool good=self->importFile&&self->importFile(f);
            self->refresh();
            self->notice.setText(good?"Loaded copy":"Invalid preset",juce::dontSendNotification);
        });
    }
    std::array<PresetRow,8> rows;
    int page=0,selected=-1;
    unsigned revision=~0u;
    std::unique_ptr<juce::AlertWindow> renameDialog;

    void saveToSelectedSlot() {
        const int destination=selected;
        if(destination<0)return;
        auto label=name.getText().trim();
        if(label.isEmpty())label=destination==0?"Default":"Preset "+juce::String(destination);
        if(!saved(destination,label)){
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Presets","Could not save this slot.");refresh();return;
        }
        // Keep the browser on its existing page after writing.
        revision=session.info().revision;
        if(destination/8==page)selected=destination;
        name.setText(label,false);
        notice.setText("Saved to PC "+juce::String(destination).paddedLeft('0',3),juce::dontSendNotification);
        refresh();
    }
    void deleteSlot(int pc,const juce::MemoryBlock& contents) {
        if(!onward::trashSlot(pc,contents)){
            notice.setText("Slot changed or unavailable",juce::dontSendNotification);refresh();return;
        }
        if(changed)changed(pc);
        auto active=session.info();
        if(active.pc==pc){
            saved(-1,active.name);
            revision=session.info().revision;
        }
        notice.setText("Deleted PC "+juce::String(pc).paddedLeft('0',3),juce::dontSendNotification);
        refresh();
    }
    void finishRename(int pc, const juce::MemoryBlock& contents, const juce::String& newName) {
        if (!onward::renameSlot(pc, contents, newName)) {
            notice.setText("Slot changed or unavailable", juce::dontSendNotification);
        } else {
            if(changed)changed(pc);
            const auto active = session.info();
            if (session.renameIfActive(pc, newName)) {
                revision = session.info().revision;
                if (name.getText() == active.name) name.setText(newName, false);
                processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
            }
            notice.setText("Renamed PC " + juce::String(pc).paddedLeft('0',3), juce::dontSendNotification);
        }
        refresh();
    }
    void askForName(int pc, juce::MemoryBlock contents) {
        auto xml = juce::AudioProcessor::getXmlFromBinary(contents.getData(), static_cast<int>(contents.getSize()));
        if (!xml || !(xml->hasTagName("OnwardStudy576")||xml->hasTagName("OnwardGlitch"))) return;
        const auto oldName = xml->getStringAttribute("presetName");
        renameDialog = std::make_unique<juce::AlertWindow>("Rename preset",
            "PC " + juce::String(pc).paddedLeft('0',3), juce::MessageBoxIconType::NoIcon, this);
        auto& dialog = *renameDialog;
        dialog.setLookAndFeel(&getLookAndFeel());
        dialog.addTextEditor("name", oldName, "Preset name");
        dialog.addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog.addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        auto* input = dialog.getTextEditor("name");
        input->setInputRestrictions(64);
        auto* confirm = dialog.getButton("Rename");
        input->onTextChange = [input,confirm]{confirm->setEnabled(input->getText().trim().isNotEmpty());};
        input->onTextChange();
        juce::Component::SafePointer<PresetDrawer> owner(this);
        dialog.enterModalState(true, juce::ModalCallbackFunction::create(
            [owner,pc,contents=std::move(contents)](int result) {
                if (owner == nullptr) return;
                auto closed = std::move(owner->renameDialog);
                if (closed && result == 1)
                    owner->finishRename(pc, contents, closed->getTextEditorContents("name").trim());
            }));
        input->grabKeyboardFocus();
        input->selectAll();
    }
    void showMenu(PresetRow& row,int pc) {
        const auto file=onward::programFile(pc);
        juce::MemoryBlock contents;
        if(!onward::readSlotBytes(pc,contents))return;
        juce::PopupMenu menu;
        menu.setLookAndFeel(&getLookAndFeel());
        const auto caption=pc==0?juce::String("Delete default preset (PC 000)"):
                                 "Delete preset (PC "+juce::String(pc).paddedLeft('0',3)+")";
        menu.addItem(1, juce::String::fromUTF8("Rename preset…"));
        menu.addItem(2,file.exists() ? caption : juce::String("Hide guide preset"));
        juce::Component::SafePointer<PresetDrawer> owner(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&row).withMousePosition(),
            [owner,pc,contents=std::move(contents)](int result) mutable {
                if (owner == nullptr) return;
                if (result == 1) owner->askForName(pc, std::move(contents));
                if (result == 2) owner->deleteSlot(pc,contents);
            });
    }
public:
    static constexpr int preferredHeight=340;
    PresetDrawer(juce::AudioProcessor& p,PresetSession& library,juce::ComboBox& channel,
                 std::function<bool(int,juce::String)> onSave)
        : processor(p),session(library),saved(std::move(onSave)),midiChannel(channel) {
        setComponentID("presetContents");
        channelLabel.setText("MIDI CH",juce::dontSendNotification);
        channelLabel.setFont(juce::FontOptions(12,juce::Font::bold));
        addAndMakeVisible(channelLabel);addAndMakeVisible(midiChannel);
        previous.setComponentID("previousPresetPage");next.setComponentID("nextPresetPage");
        saveSelected.setComponentID("savePreset");
        addAndMakeVisible(importButton);importButton.setComponentID("importCopy");
        importButton.setTooltip("Load an Onward preset without changing the saved slot.");
        importButton.onClick=[this]{choosePreset();};
        title.setText("Presets",juce::dontSendNotification);title.setFont(juce::FontOptions(19,juce::Font::bold));
        for(auto* c:std::initializer_list<juce::Component*>{&title,&notice,&pageLabel,&previous,&next,&load,&saveSelected,&name})addAndMakeVisible(*c);
        pageLabel.setJustificationType(juce::Justification::centred);
        notice.setFont(juce::FontOptions(11));notice.setJustificationType(juce::Justification::centredRight);
        previous.onClick=[this]{--page;selected=-1;refresh();};next.onClick=[this]{++page;selected=-1;refresh();};
        for(int i=0;i<8;++i){
            rows[i].contextMenu=[this,i](int pc){showMenu(rows[i],pc);};
            addAndMakeVisible(rows[i]);rows[i].onClick=[this,i]{selected=page*8+i;refresh();};
        }
        name.setInputRestrictions(64);name.setTitle("Preset name");name.setTextToShowWhenEmpty("Preset name",onwardPalette::charcoal.withAlpha(.8f));
        name.onTextChange=[this]{refreshButtons();};
        load.onClick=[this]{if(selected>=0)processor.setCurrentProgram(selected);};
        saveSelected.onClick=[this]{saveToSelectedSlot();};
        previous.setTooltip(juce::String::fromUTF8("上一页预设。"));
        next.setTooltip(juce::String::fromUTF8("下一页预设。"));
        load.setTooltip(juce::String::fromUTF8("加载选中的预设。"));
        name.setTooltip(juce::String::fromUTF8("输入要保存的预设名称。"));

    }
    std::function<void(int)> changed;
    std::function<bool(const juce::File&)> importFile;
    void refreshButtons() {
        saveSelected.setEnabled(selected>=0 && selected/8==page);
    }
    void refresh() {
        const auto active=session.info();
        if(revision!=active.revision){
            notice.setText({},juce::dontSendNotification);revision=active.revision;selected=active.pc;page=selected>=0?selected/8:0;
            name.setText(active.name,false);
        }
        pageLabel.setText(juce::String(page*8).paddedLeft('0',3)+juce::String::fromUTF8(" – ")+juce::String(page*8+7).paddedLeft('0',3),juce::dontSendNotification);
        previous.setEnabled(page>0);next.setEnabled(page<15);
        for(int i=0;i<8;++i){
            int pc=page*8+i;auto xml=onward::readSlot(pc,true);
            rows[i].showSlot(pc,xml!=nullptr,xml?xml->getStringAttribute("presetName"):juce::String{});
            const auto* recipe=xml && xml->getBoolAttribute("guideRecipe") ? onward::guideRecipe(pc) : nullptr;
            rows[i].setTooltip(juce::String::fromUTF8(recipe ? recipe->playingTip : "点按选中位置，右键可管理已保存的预设。"));
            rows[i].setToggleState(pc==selected,juce::dontSendNotification);
        }
        load.setEnabled(selected>=0 && onward::readSlot(selected,true)!=nullptr);
        saveSelected.setTooltip(selected>=0 ? juce::String::fromUTF8("将当前声音保存到 PC ")+juce::String(selected).paddedLeft('0',3)+juce::String::fromUTF8("，覆盖此位置。") : juce::String::fromUTF8("先选择要保存的位置。"));
        refreshButtons();
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(onwardPalette::warm);g.setColour(onwardPalette::charcoal.withAlpha(.6f));g.drawVerticalLine(0,0,float(getHeight()));
    }
    void resized() override {
        const bool compact=getHeight()<preferredHeight;
        const int fieldHeight=compact ? 23 : 26;
        auto area=getLocalBounds().reduced(14,compact ? 5 : 10);
        auto heading=area.removeFromTop(fieldHeight);
        midiChannel.setBounds(heading.removeFromRight(76).reduced(0,1));
        channelLabel.setBounds(heading.removeFromRight(56));
        title.setBounds(heading.removeFromLeft(82));notice.setBounds(heading);
        area.removeFromTop(3);
        auto nav=area.removeFromTop(23);
        previous.setBounds(nav.removeFromLeft(31));next.setBounds(nav.removeFromRight(31));pageLabel.setBounds(nav);
        area.removeFromTop(4);
        saveSelected.setBounds(area.removeFromBottom(fieldHeight));area.removeFromBottom(4);
        name.setBounds(area.removeFromBottom(fieldHeight));area.removeFromBottom(6);
        auto loadRow=area.removeFromBottom(fieldHeight);
        importButton.setBounds(loadRow.removeFromRight(137));loadRow.removeFromRight(5);
        load.setBounds(loadRow);area.removeFromBottom(4);
        for(size_t i=0;i<rows.size();++i)
            rows[i].setBounds(area.removeFromTop(area.getHeight()/int(rows.size()-i)).reduced(0,1));
    }
};
