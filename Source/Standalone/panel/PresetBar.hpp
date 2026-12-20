#pragma once
namespace ui {
class Bar final:public Form {
    struct Selector final:ComboBox {
        std::function<void()> manage;
        void mouseDown(const MouseEvent& e)override{
            if(e.mods.isPopupMenu()){manage();return;}
            ComboBox::mouseDown(e);
        }
    } slot;
    PresetSession& session;
    TextEditor name;
    TextButton load{"LOAD"},save{"SAVE"};
    Label notice;
    std::unique_ptr<AlertWindow> renameDialog;
    std::unique_ptr<FileChooser> chooser;
    unsigned revision=~0u,bank=~0u;
    int ticks=0;
    int selected()const{return slot.getSelectedId()-1;}
    static String pcText(int pc){return "PC "+String(pc).paddedLeft('0',3);}
    void syncSelection(bool updateName){
        auto pc=selected();String title;
        const bool ok=p.slotTitle(pc,title);
        if(updateName)name.setText(ok?title:String{},false);
        load.setEnabled(ok);save.setEnabled(pc>=0);
        const auto* recipe=onward::guideRecipe(pc);
        load.setTooltip(ok&&recipe&&!onward::programFile(pc).exists()?String::fromUTF8(recipe->playingTip):"Load "+pcText(pc));
        save.setTooltip("Save current sound to "+pcText(pc));
        ticks=0;save.setButtonText("SAVE");
    }
    void refreshNames(){
        const int pc=selected();slot.clear(dontSendNotification);
        for(int i=0;i<128;++i){
            String title;const bool ready=p.slotTitle(i,title);
            slot.addItem(pcText(i)+(ready?"  "+title:String{}),i+1);
        }
        slot.setSelectedId(pc+1,dontSendNotification);
        bank=p.libraryRevision();syncSelection(false);
    }
    void refresh(){
        refreshNames();syncSelection(true);
        if(notice.getText().isNotEmpty()) {ticks=55;notice.setVisible(true);}
    }
#include "PresetActions.inc"
    void manage(){
        const auto pc=selected();
        MemoryBlock data;
        bool ok=pc>=0&&onward::readSlotBytes(pc,data);
        PopupMenu m;
        if(pc>=0)m.addSectionHeader(pcText(pc));
        m.addItem(1,String::fromUTF8("Rename preset…"),ok);m.addItem(2,onward::programFile(pc).exists()?"Delete preset":"Hide guide preset",ok);
        m.addSeparator();m.addItem(3,String::fromUTF8("Import copy…"));
        if(findParentComponentOfClass<StandaloneFilterWindow>()){
            m.addSeparator();
            m.addItem(4,"Save current state...");
            m.addItem(5,"Load a saved state...");
            m.addItem(6,"Reset to default state");
        }
        auto self=Component::SafePointer<Bar>(this);
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(&slot),[self,pc,data](int result){
            if(!self)return;
            if(result==1)self->askForName(pc,data);
            if(result==2)self->deleteSlot(pc,data);
            if(result==3)self->chooseFile();
            if(result>=4&&result<=6)
                if(auto* w=self->findParentComponentOfClass<StandaloneFilterWindow>())w->handleMenuResult(result-2);
        });
    }
    void chooseFile(){
        chooser=std::make_unique<FileChooser>("Open an Onward preset",File{},"*.filterstate");
        auto self=Component::SafePointer<Bar>(this);
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[self](const FileChooser& c){
            if(!self||c.getResult()==File{})return;
            if(!self->p.importSound(c.getResult()))AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Onward","Invalid preset");
        });
    }
public:
    void paint(Graphics& g)override{g.fillAll(Style::paper());}
    explicit Bar(OnwardProcessor& proc):Form(proc),session(proc.session){
        setComponentID("presetBar");
        put(slot,"presetPC",14,0,185,27);primaryChoice(slot);slot.setName("Preset PC slot");
        slot.manage=[this]{manage();};slot.onChange=[this]{syncSelection(true);};
        slot.setTooltip(String::fromUTF8("选择 PC 位置后点 LOAD。右键可改名、删除或导入。"));
        put(name,"presetName",208,0,388,27);name.setColour(TextEditor::textColourId,Style::ink());name.setFont(Style::font(13.2f).withExtraKerningFactor(.02f));name.setIndents(10,1);
        name.setJustification(Justification::centredLeft);name.setInputRestrictions(64);
        name.setTextToShowWhenEmpty("Preset name",Style::ink().withAlpha(.45f));
        put(load,"loadPreset",605,0,65,27);put(save,"savePreset",679,0,65,27);
        put(notice,"presetStatus",208,0,388,27);notice.setFont(Style::font(13));notice.setColour(Label::backgroundColourId,Style::cream());notice.setVisible(false);notice.setInterceptsMouseClicks(false,false);
        notice.setJustificationType(Justification::centredRight);
        for(auto* b:{&load,&save}){b->getProperties().set("primary",true);b->getProperties().set("compact",true);}
        load.onClick=[this]{
            if(selected()<0)return;
            p.refreshProgram(selected());syncSelection(true);
            if(load.isEnabled())p.setCurrentProgram(selected());
        };
        save.onClick=[this]{
            const int n=selected();if(n<0)return;
            auto title=name.getText().trim();
            if(title.isEmpty())title=n==0?"Default":"Preset "+String(n);
            if(!p.saveSelection(n,title)){
                AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Onward","Could not save "+pcText(n));return;
            }
            update();save.setButtonText("SAVED");ticks=35;
        };
        slot.setSelectedId(0,dontSendNotification);update();
    }
    void update(){
        if(bank!=p.libraryRevision())refreshNames();
        auto info=session.info();
        if(revision!=info.revision){
            revision=info.revision;slot.setSelectedId(std::max(info.pc,0)+1,dontSendNotification);
            syncSelection(true);if(info.name.isNotEmpty())name.setText(info.name,false);
        }
        if(ticks&&!--ticks){save.setButtonText("SAVE");notice.setVisible(false);}
    }
};
}
