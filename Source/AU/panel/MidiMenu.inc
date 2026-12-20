        channels.setComponentID("midiChannel");channels.setTitle("MIDI input channel");
        channels.addItem("All",1);for(int i=1;i<=16;++i)channels.addItem(juce::String(i),i+1);
        channels.addSeparator();
        channels.addItem(juce::String::fromUTF8(p.mc6Timing.load()?"MC6 抓取 / MIX · 已开启":"MC6 抓取 / MIX · 已关闭"),100);
        channels.addItem(juce::String::fromUTF8(p.mc6Cadence.load()?"MC6 周期抓取 · 已开启":"MC6 周期抓取 · 已关闭"),101);
        channels.onChange=[this]{
            if(channels.getSelectedId()==101){
                const bool cadence=!p.mc6Cadence.load();
                if(cadence)p.mc6Timing.store(true);
                p.mc6Cadence.store(cadence);
                channels.setSelectedId(p.channel.load()+1,juce::dontSendNotification);
                channels.changeItemText(101,juce::String::fromUTF8(cadence?"MC6 周期抓取 · 已开启":"MC6 周期抓取 · 已关闭"));
                channels.changeItemText(100,juce::String::fromUTF8(p.mc6Timing.load()?"MC6 抓取 / MIX · 已开启":"MC6 抓取 / MIX · 已关闭"));
                return;
            }
            if(channels.getSelectedId()==100){
                const bool on=!p.mc6Timing.load();
                p.mc6Timing.store(on);
                if(!on){p.mc6Cadence.store(false);channels.changeItemText(101,juce::String::fromUTF8("MC6 周期抓取 · 已关闭"));}
                channels.setSelectedId(p.channel.load()+1,juce::dontSendNotification);
                channels.changeItemText(100,juce::String::fromUTF8(on?"MC6 抓取 / MIX · 已开启":"MC6 抓取 / MIX · 已关闭"));
                return;
            }
            const int channel=channels.getSelectedId()-1; if(channel<0||channel>16)return;
            if(p.wrapperType!=juce::AudioProcessor::wrapperType_Standalone || onward::storeChannel(channel))
                p.channel.store(channel);
            else channels.setSelectedId(p.channel.load()+1,juce::dontSendNotification);
        };

