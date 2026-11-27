#pragma once
#include "ReverseCapture.hpp"
#include "FreeSizeScale.hpp"
#include <cmath>
#include <iterator>

// A held pair has a common slice clock. The small measured phase advance at
// each handoff determines whether two copies of a pitched note add or cancel.
struct HeldTiming {
    float periodMs, slipMs;
    static HeldTiming fromSize(float ms, bool faster) {
        struct Point {float time, slowAdvance, userAdvance;};
        static constexpr Point points[] = {
            {float(onward::freeSize::atCC(0)),8.29f,9.50f}, {float(onward::freeSize::atCC(32)),8.29f,9.50f},
            {float(onward::freeSize::atCC(48)),7.33f,9.50f}, {float(onward::freeSize::atCC(64)),6.40f,10.65f},
            {float(onward::freeSize::atCC(80)),5.60f,7.58f}, {float(onward::freeSize::atCC(96)),13.60f,7.58f},
            {float(onward::freeSize::atCC(127)),13.60f,7.58f}
        };
        auto upper=std::lower_bound(std::begin(points)+1,std::end(points)-1,ms,
            [](const Point& p,float value){return p.time<value;});
        const Point& low=*(upper-1);
        const float t=std::clamp((ms-low.time)/(upper->time-low.time),0.f,1.f);
        const float left=faster?low.userAdvance:low.slowAdvance;
        const float right=faster?upper->userAdvance:upper->slowAdvance;
        // The knob already supplies the calibrated period. Only handoff
        // phase advances are interpolated here.
        return {ms,left+t*(right-left)};
    }
};
// Follow the body of a held note. Averaging power makes small changes in playing
// level distinguishable from the moving waveform peaks of a vibrato or tremolo.
struct HeldInputLevel {
    float sumSquares=0, firstStage=0, power=0;
    float localMean=0, variation=0, capturedPeak=0, timeBelow=0;
    int frames=0;

    void sample(float input) {
        sumSquares += input * input;
        ++frames;
    }
    void update(float dt, bool capture) {
        if (frames == 0) return;
        const float meanSquare = sumSquares / float(frames);
        sumSquares=0;
        frames=0;
        const float follow = std::min(1.f, dt/.04f);
        firstStage += follow * (meanSquare - firstStage);
        power += follow * (firstStage - power);
        localMean += std::min(1.f, dt/.12f) * (power - localMean);
        variation += std::min(1.f, dt/.10f) * (std::abs(power-localMean) - variation);
        if (capture) { capturedPeak=power; timeBelow=0; }
        capturedPeak = std::max(capturedPeak, power);
        const float margin=std::max(capturedPeak*.003f, 5.f*variation);
        timeBelow = capturedPeak-power > margin ? std::min(1.f,timeBelow+dt) : 0.f;
    }
    bool hasFallen() const { return timeBelow > .35f; }
};
struct HeldGlitchHead {
    // Read the existing capture memory with a fractional, independently phased head.
    // Keeping the fade local lets the old slice release while the next one attacks.
    double pos=0, span=1;
    float age=-1, scale=1, steady=1, gain=0, target=0;
    bool first=false, naturalRelease=false;
    float phraseRise=0,phraseHold=0,fadeAge=-1,fadeGain=0,fadeSpan=1,fadeLift=0;
    float crestPower=0, filteredPower=0;

    void observeInput(float x) {
        const float power=x*x;
        // 75 us power follower at the calibration rate of 48 kHz.
        constexpr float follow=.24253487f;
        filteredPower+=follow*(power-filteredPower);
        crestPower=std::max(crestPower,filteredPower);
    }

    void begin(float periodSamples, double lagSamples, float speed, bool initial) {
        span=std::max(2.f,periodSamples);
        pos=std::fmod(-lagSamples,span);
        if(pos<0) pos+=span;
        age=0;
        gain=target=0;
        steady=1;
        scale=speed;
        first=initial;
        naturalRelease=false;
        phraseRise=0;
        fadeAge=-1;
        fadeLift=0;
        crestPower=filteredPower=0;
    }
    static float curve(float x) {
        x=std::clamp(x,0.f,1.f);
        return x*x*(3.f-2.f*x);
    }
    void advance(float dtSamples,float sustainCount) {
        if(age<0)return;
        age+=dtSamples/float(span);
        if (fadeAge>=0) {
            const float elapsed=age-fadeAge;
            // Bring the surviving bank up smoothly once the previous splice is over.
            const float level=fadeLift>0 ? fadeGain+fadeLift*curve(elapsed/.03f) : fadeGain;
            target=level*curve(1.f-elapsed/fadeSpan);
            if (age>=fadeAge+fadeSpan+1)age=-1;
            return;
        }
        if (phraseRise>0) {
            const float release=phraseHold+sustainCount;
            target=curve(age/phraseRise)*std::clamp(1.f-(age-release)/phraseRise,0.f,1.f);
            if (age>=release+phraseRise+1)age=-1;
            return;
        }
        const float rise=(first ? 6.7f : 7.9f)*scale;
        const float lead=(first ? 1.83f : .12f)*scale;
        const float stay=(1.f-steady)*std::max(0.f,sustainCount-1.f);
        const float fall=(first ? 7.4f : 11.8f-3.8f*steady)*scale;
        const float release=lead+rise+stay;
        target=curve((age-lead)/rise)*(1.f-curve((age-release)/fall));
        if(naturalRelease) {
            // A completed USER bank holds for the sustain count before fading
            // linearly. A new bank can still crossfade with it during its rise.
            const float slices=8.f*scale;
            const float naturalEnd=8.f+sustainCount+slices;
            target=curve((age-lead)/rise)*std::clamp((naturalEnd-age)/slices,0.f,1.f);
            if(age>naturalEnd+1)age=-1;
            return;
        }
        if(age>release+fall+1)age=-1;
    }
    float next(const ReverseCapture& bank,float smoothing,float edgeSamples) {
        gain+=smoothing*(target-gain);
        if(age<0)return 0;
        const int i=int(pos);
        float x=0;
        if(i<bank.available()) {
            x=bank.read(pos);
            // Taper the splice without moving the head or shortening its period.
            const double end=std::min(span,double(bank.available()));
            const float edge=float(std::min(pos,end-pos));
            if(edge<edgeSamples)x*=curve(edge/edgeSamples);
        }
        pos+=1;
        if(pos>=span)pos-=span;
        return gain*x;
    }
};

// The repeat decision is sensitive to the peak between host samples. Meter the
// same 48 kHz grid at each device rate; the audio and the slice clocks stay native.
class CaptureMeterClock {
    const double step;
    double next=2;
    float a=0,b=0,c=0;
public:
    explicit CaptureMeterClock(float rate):step(rate/48000.0) {}
    void sample(float x,HeldGlitchHead* recording) {
        if(step==1.0) {
            if(recording)recording->observeInput(x);
            return;
        }
        while(next < 1.0) {
            if(recording) {
                const float t=static_cast<float>(next);
                const float p=(c-a)*.5f;
                const float q=a-2.5f*b+2.f*c-.5f*x;
                const float r=(x-a)*.5f+1.5f*(b-c);
                recording->observeInput(b+t*(p+t*(q+t*r)));
            }
            next+=step;
        }
        next-=1.0;
        a=b;b=c;c=x;
    }
};
