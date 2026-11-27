#include <juce_audio_utils/juce_audio_utils.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <chrono>
#include <algorithm>
extern juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    const int rate = std::atoi(argv[1]), block = std::atoi(argv[2]);
    std::ifstream schedule(argv[3]);
    if (!schedule) return 3;
    for (int i = 4; i + 1 < argc; i += 2) {
        bool found = false;
        for (auto* param : processor->getParameters()) {
            auto* p = dynamic_cast<juce::RangedAudioParameter*>(param);
            if (p && p->paramID == argv[i]) {
                p->setValueNotifyingHost(p->convertTo0to1(std::atof(argv[i+1])));
                found = true;
                break;
            }
        }
        if (!found) return 4;
    }
    processor->setRateAndBufferSizeDetails(rate, block);
    processor->prepareToPlay(rate, block);
    const bool stereoInput=std::getenv("ONWARD_RENDER_STEREO")!=nullptr;
    const size_t channels=stereoInput ? 2 : 1;
    std::vector<float> dry(channels*block), wet(2*block);
    int64_t next, start = 0;
    int status, value;
    bool have = bool(schedule >> next >> status >> value);
    size_t n;
    std::vector<double> durations;
    while ((n = std::fread(dry.data(), channels*sizeof(float), block, stdin))) {
        juce::AudioBuffer<float> audio(2, int(n));
        juce::MidiBuffer midi;
        while (have && next < start + int64_t(n)) {
            if (next < start) return 5;
            if (status == 242)
                midi.addEvent(juce::MidiMessage::songPositionPointer(value), int(next-start));
            else if (status >= 256)
                midi.addEvent(juce::MidiMessage::controllerEvent(2,status-256,value),int(next-start));
            else
                midi.addEvent(juce::MidiMessage(status), int(next-start));
            have = bool(schedule >> next >> status >> value);
        }
        for (int ch = 0; ch < 2; ++ch) {
            if(stereoInput){
                for(size_t i=0;i<n;++i)audio.setSample(ch,int(i),dry[2*i+ch]);
            } else audio.copyFrom(ch,0,dry.data(),int(n));
        }
        const auto began=std::chrono::steady_clock::now();
        processor->processBlock(audio, midi);
        durations.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count());
        for (size_t i=0;i<n;++i) { wet[2*i]=audio.getSample(0,int(i)); wet[2*i+1]=audio.getSample(1,int(i)); }
        std::fwrite(wet.data(), sizeof(float)*2, n, stdout);
        start += n;
    }
    std::sort(durations.begin(),durations.end());
    if(!durations.empty()) {
        const double deadline=double(block)/rate;
        const auto late=durations.end()-std::upper_bound(durations.begin(),durations.end(),deadline);
        std::fprintf(stderr,"%zu %.6f %.6f %td\n",durations.size(),durations[size_t(.99*(durations.size()-1))]/deadline,durations.back()/deadline,late);
    }
    processor->releaseResources();
}
