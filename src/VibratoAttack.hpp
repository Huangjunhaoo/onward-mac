#pragma once
#include <algorithm>
#include <cmath>

// Identify a gently moving, periodic note before applying the pedal's sustained
// USER attack. Complex or noisy crossings leave the existing attack in charge.
class VibratoAttack {
    float rate, filterCoefficient;
    float filtered=0, previous=0, elapsed=0;
    float lastPeriod=0, meanPeriod=0, extreme=0, turnAge=0;
    float steadyPeriod=0, steadyTime=0, excursionLow=0, excursionHigh=0;
    bool returningToPitch=false;
    float departureAge=0;
    int direction=0, turns=0;
    bool tracking=false, hasSteadyLead=false;

    void startPeriod(float period) {
        lastPeriod=meanPeriod=extreme=period;
        steadyPeriod=period;
        steadyTime=0;
        excursionLow=excursionHigh=0;
        returningToPitch=false;
        departureAge=0;
        hasSteadyLead=false;
        direction=turns=0;
        turnAge=0;
    }
    void observe(float period) {
        if (period < rate/1600.f || period > rate/65.f ||
            std::abs(period-lastPeriod) > .004f*period) {
            startPeriod(period);
            return;
        }
        lastPeriod=period;
        meanPeriod += std::min(1.f,period/(.016f*rate))*(period-meanPeriod);
        turnAge += period/rate;
        const float margin=.00085f*meanPeriod;
        // A settled pitch provides the reference for recognising the first
        // return of a delayed vibrato, before a second oscillation is available.
        if (!hasSteadyLead) {
            if (std::abs(meanPeriod-steadyPeriod)>margin) {
                steadyPeriod=meanPeriod;
                steadyTime=0;
            } else {
                steadyTime+=period/rate;
                steadyPeriod+=std::min(1.f,period/(.04f*rate))*(meanPeriod-steadyPeriod);
                hasSteadyLead=steadyTime>=.24f;
            }
        } else {
            const float shift=(meanPeriod-steadyPeriod)/steadyPeriod;
            excursionLow=std::min(excursionLow,shift);
            excursionHigh=std::max(excursionHigh,shift);
            if (excursionHigh>.00042f || excursionLow<-.00042f)
                departureAge=std::min(.2f,departureAge+period/rate);
            returningToPitch |= (excursionHigh>.00055f && shift<excursionHigh-.00035f)
                             || (excursionLow<-.00055f && shift>excursionLow+.00035f);
        }
        if (direction==0) {
            if (std::abs(meanPeriod-extreme)>margin) {
                direction=meanPeriod>extreme ? 1 : -1;
                extreme=meanPeriod;
                turnAge=0;
            }
            return;
        }
        if (direction*(meanPeriod-extreme)>=0) {
            extreme=meanPeriod;
        } else if (direction*(extreme-meanPeriod)>margin) {
            turns=turnAge>=.045f && turnAge<=.43f ? std::min(turns+1,3) : 0;
            direction=-direction;
            extreme=meanPeriod;
            turnAge=0;
        }
    }
public:
    explicit VibratoAttack(float sampleRate)
        :rate(sampleRate),filterCoefficient(-std::expm1(-2.f*3.14159265f*950.f/sampleRate)) {}
    void reset() {
        tracking=false;
        turns=0;
        hasSteadyLead=false;
    }
    void sample(float x) {
        filtered+=filterCoefficient*(x-filtered);
        elapsed=std::min(elapsed+1.f,rate);
        if (previous<=0 && filtered>0) {
            const float past=filtered/(filtered-previous);
            if (tracking) observe(elapsed-past);
            else {startPeriod(0); tracking=true;}
            elapsed=past;
        }
        previous=filtered;
    }
    bool detected() const {
        return (hasSteadyLead && returningToPitch) || (turns>=2 && turnAge<.44f);
    }
    bool followsSteadyNote() const {return hasSteadyLead;}
    bool startingMotion() const {return hasSteadyLead && departureAge>0 && departureAge<.14f;}
    static float gain(float position) {
        // Gain measured from the pedal at sixteenth-intervals of its USER
        // attack, after accounting for the level of the repeated recording.
        static constexpr float level[]={0,.0011f,.0052f,.0156f,.0356f,.0675f,.1125f,.1707f,
            .2414f,.3241f,.4171f,.5175f,.6218f,.7265f,.8293f,.9233f,.9909f,1.f};
        float index=std::clamp(position*16.f,0.f,17.f);
        int i=std::min(int(index),16);
        return level[i]+(index-i)*(level[i+1]-level[i]);
    }
};
