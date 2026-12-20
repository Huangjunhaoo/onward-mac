#include "onward/PairClock.hpp"
#include <juce_audio_utils/juce_audio_utils.h>
#include "HostTimeline.hpp"
#include "MonitorClick.hpp"
#include <sstream>
#include "Live.hpp"
#include "DesignStyle.hpp"
#include "Wordmark.hpp"
#include "MidiClock.hpp"

#include "ProgramSlots.hpp"
#include "PresetSession.hpp"

namespace {
using APVTS=juce::AudioProcessorValueTreeState;
constexpr auto count=std::size(spec);
bool bipolar(const juce::String& id){return id=="octave"||id=="texture"||id=="filter";}
int signedPercent(float raw){return juce::roundToInt((raw-64.f)*100.f/(raw<64.f?64.f:63.f));}
juce::String signedText(float raw){
    int v=signedPercent(raw);return (v>0?juce::String("+"):juce::String())+juce::String(v)+"%";
}
float signedValue(const juce::String& text){
    float v=juce::jlimit(-100.f,100.f,text.getFloatValue());return std::round(64.f+v*(v<0?64.f:63.f)/100.f);
}
void configureBipolarSlider(juce::Slider& slider){
    // MIDI has 64 steps below neutral and 63 above it. Keep raw CC64 exactly
    // at the visual centre, without changing stored values or the DSP mapping.
    slider.setNormalisableRange(juce::NormalisableRange<double>(0,127,
        [](double,double,double p){return p<=.5?p*128.:64.+(p-.5)*126.;},
        [](double,double,double v){return v<=64?v/128.:.5+(v-64.)/126.;},
        [](double,double,double v){return std::round(std::clamp(v,0.,127.));}));
    slider.setDoubleClickReturnValue(true,64);
}
// Measured free-running loop periods, in milliseconds, at five physical Size positions.
constexpr std::array<float,5> measuredCC{0,32,64,96,127};
constexpr std::array<float,5> sensitivityFloorDb{-12,-40,-42,-44,-60};
float mapMeasuredControl(float value,const std::array<float,5>& from,const std::array<float,5>& to){
    const auto upper=std::lower_bound(from.begin()+1,from.end()-1,value);
    const size_t i=size_t(upper-from.begin());
    const float fraction=std::clamp((value-from[i-1])/(from[i]-from[i-1]),0.f,1.f);
    return to[i-1]+fraction*(to[i]-to[i-1]);
}
// 0.2.54 used the arm64 fused multiply-add for snapping to fractional
// parameter steps. Preserve the archived point on its own lattice. New
// points keep Study's unfused rounding. Audio math never changes modes.
struct SavedGrid {
    using Point=std::atomic<float>;
    std::array<Point, std::size(spec)+2> saved{};
    SavedGrid(){for(auto& x:saved)x=-999.f;}
    static float snap(float low,float high,float step,float value,float saved) noexcept {
        // Keep the exact incoming position when it survives a host
        // normalization round trip. The UI still has its ordinary step.
        // This also retains an archived arm64 point during a restore.
        if(saved>=low && saved<=high){
            const float norm=(saved-low)/(high-low);
            if(value==saved || value==low+(high-low)*norm)return saved;
        }
        auto i=std::floor((value-low)/step+.5f);
        const auto fused=std::fma(i,step,low);
        return std::clamp(fused==saved ? fused : low+i*step,low,high);
    }
    juce::NormalisableRange<float> range(size_t index,float a,float b,float step){
        if(step<=0||step>=1)return {a,b,step};
        // SIZE's last 0.001 ms step is just below the nominal upper bound.
        // Report that exact step as full scale to the host. Keep the input
        // mapping and all stored millisecond values on the original grid.
        const bool isSize=index<count && juce::String(spec[index].id)=="timeMs";
        const float sizeTop=isSize?snap(a,b,step,b,-999.f):b;
        juce::NormalisableRange<float> r(a,b,
            [](float lo,float hi,float x){return lo+(hi-lo)*x;},
            [isSize,sizeTop](float lo,float hi,float x){
                if(isSize && x==sizeTop)return 1.f;
                return (x-lo)/(hi-lo);
            },
            [point=&saved[index],step](float lo,float hi,float x){return snap(lo,hi,step,x,point->load());});
        r.interval=step;
        return r;
    }
};
APVTS::ParameterLayout makeLayout(SavedGrid& grid){
    APVTS::ParameterLayout layout;
    for(size_t i=0;i<count;++i){
        // Keep 0.2.31 automation indices stable. Freeze controls are appended below.
        if(i==3 || i==7)continue;
        const auto& p=spec[i];
        auto name=juce::String(p.label);
        if(juce::String(p.id)=="timeMs")name="Size (ms)";
        if(juce::String(p.id)=="timeNote")name="Size (note)";
        if(*p.choices){
            auto options=juce::StringArray::fromTokens(p.choices,"|","");
            layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(p.id,1),name,options,int(p.initial)));
        }else if(bipolar(p.id)){
            auto attrs=juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v,int){return signedText(v);})
                           .withValueFromStringFunction(signedValue);
            layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(p.id,1),name,juce::NormalisableRange<float>(0,127,1),p.initial,attrs));
        }else layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(p.id,1),name,
                        grid.range(i,p.lo,p.hi,p.step),p.initial));
    }
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("manual",1),"Manual capture",false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("clockFollow",3),"Receive MIDI clock",true));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("inputDb",1),"Input dB",grid.range(count,-36,12,.1f),0.f,"dB"));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("miso",1),"MISO",false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("freezeOn",1),"Freeze",true));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("freezeDb",1),"Freeze level",grid.range(count+1,-36,0,.1f),0.f,"dB"));
    for(const auto& option:onward::performance::settings) {
        if(option.hi==1)
            layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(option.id,1),option.label,option.initial!=0));
        else layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(option.id,1),option.label,
                    juce::NormalisableRange<float>(option.lo,option.hi,option.step),option.initial));
    }
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("misoRight",1),"Use input 2 for MISO",false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("expression",3),"Expression",juce::NormalisableRange<float>(-1,127,1),-1.f));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("polarity",3),"Reverse expression",false));
    return layout;
}
class OnwardProcessor final:public juce::AudioProcessor, private juce::Timer {
#include "Runtime.inc"
#include "PanelHelp.hpp"
#include "OnwardViews.hpp"
#include "PresetBar.hpp"
#include "Connections.hpp"
#include "PedalPanel.hpp"
juce::AudioProcessorEditor* OnwardProcessor::createEditor(){
    return new Panel(*this);
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new OnwardProcessor;}
