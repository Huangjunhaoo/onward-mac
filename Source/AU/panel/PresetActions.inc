    void deleteSlot(int pc,const juce::MemoryBlock& contents) {
        if(!onward::trashSlot(pc,contents)){
            notice.setText("Slot changed or unavailable",juce::dontSendNotification);refresh();return;
        }
        p.refreshProgram(pc);
        auto active=session.info();
        if(active.pc==pc){
            p.saveSelection(-1,active.name);
            revision=session.info().revision;
        }
        notice.setText("Deleted PC "+juce::String(pc).paddedLeft('0',3),juce::dontSendNotification);
        refresh();
    }
    void finishRename(int pc, const juce::MemoryBlock& contents, const juce::String& newName) {
        if (!onward::renameSlot(pc, contents, newName)) {
            notice.setText("Slot changed or unavailable", juce::dontSendNotification);
        } else {
            p.refreshProgram(pc);
            const auto active = session.info();
            if (session.renameIfActive(pc, newName)) {
                revision = session.info().revision;
                if (name.getText() == active.name) name.setText(newName, false);
                p.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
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
        juce::Component::SafePointer<Bar> owner(this);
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
