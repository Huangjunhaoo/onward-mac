#pragma once

inline juce::String onwardPanelHelp(const char* id) {
    static constexpr std::pair<const char*,const char*> descriptions[] = {
        {"timeMs","自由模式下的采样重复时长，以毫秒为单位。"},
        {"timeNote","同步模式下的重复时值，跟随当前速度。"},
        {"wet","调节原声与效果声的比例。"},
        {"octave","中央为原音高，向左降低八度，向右升高八度。"},
        {"error","调节所选 Error 类型对重复的影响程度。"},
        {"sustain","控制抓到的声音持续多少个重复周期。"},
        {"texture","中央为干净音色，向左降低采样率，向右增加驱动。"},
        {"errorType","选择 Error 主要改变的部分：时序、质感或播放方式。"},
        {"fadeType","选择慢淡入、自定义淡入或快淡入。"},
        {"animate","选择颤音、关闭调制或合唱。"},
        {"spread","打开立体声扩展。"},
        {"latch","开启时点 HOLD 锁定，再点释放。关闭时按住锁定，松开释放。"},
        {"reverse","反向播放 Glitch 捕获的片段。"},
        {"halfSpeed","以半速播放所采样的声音。"},
        {"sidechain","让 Freeze 随 Glitch 的重复周期起伏，SIZE 决定周期。"},
        {"duck","弹奏时压低效果声，让拨弦更清楚。Duck Depth 控制深度。"},
        {"trails","关闭引擎后，让已经抓到的声音继续衰减。"},
        {"kill","只输出效果声，移除直通原声。"},
        {"rampEnabled","开启自动扫动。先选至少一个目标，并打开 Glitch 或 Freeze。"},
        {"rampSize","让 Ramp 扫动 SIZE。同步模式下扫动音符时值，自由模式下扫动毫秒值。"},
        {"rampError","让 Ramp 自动扫动 ERROR。"},
        {"rampSustain","让 Ramp 自动扫动 SUSTAIN。"},
        {"rampTexture","让 Ramp 自动扫动 TEXTURE。"},
        {"rampOctave","让 Ramp 自动扫动 OCTAVE。"},
        {"bounce","开启时，在起点和旋钮设定值之间往返。关闭时，只扫到设定值一次并停住。"},
        {"sweep","选择扫动起点。开启从最大值出发，关闭从最小值出发，另一端都是旋钮设定值。"},
        {"rampSpeed","控制 Ramp 单程的速度。数值越大，到达另一端越快。"},
        {"errorRouting","选择由哪个引擎接收 ERROR。BOTH 同时分配给两个引擎。"},
        {"shapeRouting","选择由哪个引擎接收 SUSTAIN 和 FADE。"},
        {"effectsRouting","选择由哪个引擎接收 OCTAVE、TEXTURE、ANIMATE 和 EQ。"},
        {"balance","调节 Glitch 与 Freeze 的相对电平。"},
        {"duckDepth","调节 Duck 的压低深度，以及 Sidechain 对 Freeze 的影响。"},
        {"errorBlend","调节其他 Error 类型混入当前类型的程度。"},
        {"expression","双击关闭。接管选中的调制目标；未指定目标时控制 MIX。"},
        {"polarity","反转 Expression 的行程。"},
        {"filter","中央为平直。向左低通，向右高通。"},
        {"threshold","设置抓音的触发阈值。−42 dB 比 −26 dB 更灵敏，轻拨也容易抓到。想减少误触发，就把数值调高。"},
        {"fadeUser","在 USER 淡入模式下调节淡入时间。"},
        {"tempo","Free 使用毫秒。Sync 使用拍速和音符时值。"},
        {"bpm","内部速度。收到宿主速度或 MIDI 时钟时跟随外部速度。"},
        {"inputDb","调节进入抓音和效果处理之前的输入增益。"},
        {"level","调节总输出电平。"},
        {"freezeDb","只调节 Freeze 的输出电平。"}
    };
    for(const auto& entry:descriptions)
        if(std::strcmp(id,entry.first)==0)return juce::String::fromUTF8(entry.second);
    return {};
}
