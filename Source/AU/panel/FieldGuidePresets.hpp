#pragma once
#include "FreeSizeScale.hpp"

namespace onward {
struct GuideValue { const char* id; float value; };
struct GuideRecipe {
    const char* name;
    const char* playingTip;
    std::initializer_list<GuideValue> controls;
};

// Chase Bliss, A Field Guide to Onward, ONW01. Printed pp. 24–25, 28–29, 37 and 39.
// Pictured knob angles are approximate. Unpictured controls start from the
// p. 6 starter and p. 14 hidden settings. Routing-only examples get a moderate
// Error / Effects setting so the named routes are audible. HOLD is a playing gesture.
inline const GuideRecipe guideRecipes[]={
    {"Sub Synth","低八度 Freeze 跟随每次拨弦。",{{"glitchOn",0},{"octave",0}}},
    {"Living Pad","先弹一个和弦，再按 Freeze 的 HOLD 锁住 Pad。",{{"glitchOn",0},{"error",42}}},
    {"Instant Eno","慢慢换音，等新的 Pad 淡入。",{{"glitchOn",0},{"sizePosition",106},{"wet",100},{"octave",85},{"error",10},{"texture",53},{"errorType",0},{"fadeType",0},{"animate",2}}},
    {"Auto-Repeater","每个新音都会替换并重复。降低 SUSTAIN 可缩短尾音。",{{"freezeOn",0}}},
    {"Swelling Delay","留出拨弦间隔，让较短的重复慢慢浮现。",{{"freezeOn",0},{"sizePosition",42},{"sustain",42},{"fadeType",0}}},
    {"True Glitch","CONDITION 让重复时断时续。ERROR 控制变化量。",{{"freezeOn",0},{"error",64},{"errorType",1}}},
    {"Speedy Starter","弹到喜欢的短句，再按 Glitch 的 HOLD 保存这次抓音。",{{"freezeOn",0},{"octave",85}}},
    {"Dancing Drone","弹出持续音再锁住 Freeze，听 PLAYBACK 带来的音高变化。",{{"glitchOn",0},{"error",21},{"errorType",2}}},
    {"Uh Oh","三种 Error 可以混合出现，ERROR 调节总体强度。",{{"error",21},{"errorBlend",127},{"spread",1}}},
    {"Complex Couple","Error 分给 Glitch，Effects 分给 Freeze，两边共用 Shape。",{{"errorRouting",0},{"effectsRouting",2},{"error",64},{"octave",85},{"texture",47},{"animate",2}}},
    {"Frantic Company","三个处理组都分给 Glitch，短促的重复叠在持续的 Freeze 上。",{{"errorRouting",0},{"shapeRouting",0},{"effectsRouting",0},{"sustain",0},{"fadeType",2},{"error",90},{"texture",45}}}
};
inline const GuideRecipe* guideRecipe(int pc){
    constexpr int firstSlot=8;
    return pc>=firstSlot && pc<firstSlot+int(std::size(guideRecipes)) ? &guideRecipes[pc-firstSlot] : nullptr;
}
inline std::unique_ptr<juce::XmlElement> guideSlot(const GuideRecipe& recipe,bool metadataOnly=false) {
    auto xml=std::make_unique<juce::XmlElement>("OnwardStudy576");
    xml->setAttribute("presetName",recipe.name);
    xml->setAttribute("guideRecipe",1);
    if(metadataOnly)return xml;
    auto put=[&](const GuideValue& control) {
        const bool isSize=std::strcmp(control.id,"sizePosition")==0;
        const char* id=isSize ? "timeMs" : control.id;
        auto* item=xml->getChildByAttribute("id",id);
        if(item==nullptr){item=xml->createNewChildElement("PARAM");item->setAttribute("id",id);}
        item->setAttribute("value",isSize ? freeSize::atPosition(control.value/127.) : double(control.value));
    };
    // Input jack, MIDI channel and gain staging belong to the player's rig.
    for(auto control:std::initializer_list<GuideValue>{
        {"glitchOn",1},{"freezeOn",1},{"manual",0},{"tempo",0},{"sizePosition",127},
        {"wet",50},{"balance",50},{"octave",64},{"error",0},{"sustain",127},{"texture",64},
        {"errorType",2},{"fadeType",2},{"animate",1},{"errorBlend",0},{"fadeUser",64},{"filter",64},
        {"shapeRouting",1},{"errorRouting",1},{"effectsRouting",1},{"halfSpeed",0},{"reverse",0},
        {"spread",0},{"duckDepth",64},{"duck",0},{"sidechain",0},{"trails",0},{"kill",0},{"rampSize",0},{"rampError",0},
        {"rampSustain",0},{"rampTexture",0},{"rampOctave",0},{"rampSpeed",64},{"bounce",0},{"sweep",0},{"rampEnabled",1}
    })put(control);
    for(auto control:recipe.controls)put(control);
    return xml;
}
}
