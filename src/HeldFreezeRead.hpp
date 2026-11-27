// Stagger the reads of a held Freeze bank before its master release envelope.
struct HeldFreezeRead {
    static constexpr int voices=8, bins=64;
    std::array<float,512> window{};
    struct Head {float wide=0, focused=0, weight=0, jitter=0;};
    std::array<std::array<Head,voices>,2> heads{};
    std::array<float,bins> energy{};
    float fs=48000,blend=0,step=0,span=500;
    float first=0,last=1,focusGain=1,latePowerRatio=0;
    bool sparse=false;
    double phase=0,bankAge=0;
    bool manualLateRead=false;
    bool measuring=false,wasHeld=false,hasRegion=false;
    uint32_t seed=0x827add19u;
    void prepare(float rate){
        fs=rate;step=1.f/(rate*.08f);
        for(size_t i=0;i<window.size();++i)
            window[i]=.5f-.5f*std::cos(6.283185307179586*i/window.size());
    }
    void captured(float bankMs,bool observeCapture){
        bankAge=0;span=std::max(1.f,bankMs);energy.fill(0);
        latePowerRatio=0;hasRegion=false;measuring=observeCapture;sparse=false;first=0;last=1;focusGain=1;
    }
    void observe(float sample){
        if(!measuring)return;
        if(bankAge<span){
            int bin=std::min(bins-1,int(bins*bankAge/span));
            energy[bin]+=sample*sample;
            return;
        }
        measuring=false;
        float total=0;for(float e:energy)total+=e;
        if(total<1.e-13f)return;
        latePowerRatio=recentPowerRatio(bins);
        float cumulative=0;
        for(int i=0;i<bins;++i){
            if(cumulative<.05f*total)first=float(i)/bins;
            cumulative+=energy[i];
            if(cumulative>=.95f*total){last=float(i+1)/bins;break;}
        }
        sparse=last-first<.20f;
        focusGain=std::pow(std::max(.015f,last-first),sparse ? .48f : .30f);
        hasRegion=true;
    }
    float grainContrast(int count) const {
        if(count<2)return 0;
        float total=0, rmsSum=0;
        for(int i=0;i<count;++i){
            total+=energy[i];
            rmsSum+=std::sqrt(energy[i]);
        }
        if(total<1.e-14f)return 0;
        const float occupancy=rmsSum*rmsSum/(count*total);
        return std::clamp((1.f-occupancy)*3.f,0.f,1.f);
    }
    float recentPowerRatio(int count) const {
        float total=0,late=0;
        const int start=2*count/3;
        for(int i=0;i<count;++i){
            total+=energy[i];
            if(i>=start)late+=energy[i];
        }
        if(total<1.e-13f)return 0;
        return late*count/(total*(count-start));
    }
    void advance(bool active,float periodMs,float bankMs,int mode,bool manual){
        bankAge+=1000./fs;
        const bool entering=active && !wasHeld;
        wasHeld=active;
        blend=std::clamp(blend+(active?step:-step),0.f,1.f);
        if(blend==0.f)return;
        const float length=std::max(1.f,bankMs);
        const float requested=std::max(4.f,periodMs)*(mode==2?2.9f:mode==1?2.7f:2.3f);
        const bool useRegion=(mode==0 || sparse) && hasRegion;
        manualLateRead=manual && mode==2 && !useRegion;
        const float duration=manualLateRead ? std::min(requested,.25f*length) : useRegion ?
            std::min(requested,std::max(24.f,(last-first)*length)) : std::min(.67f*length,requested);
        const double increment=1000./(fs*std::max(1.f,duration));
        phase+=increment;phase-=std::floor(phase);
        for(int c=0;c<2;++c){
            for(int i=0;i<voices;++i){
                Head& head=heads[c][i];
                double ph=phase+(i+.5*c)/voices;ph-=std::floor(ph);
                if(entering || ph<increment){
                    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
                    head.jitter=float(seed>>8)/16777216.f-.5f;
                    const float lane=(i+(c?.71f:.23f)+.43f*head.jitter)/voices;
                    head.wide=lane*length;
                    // Align the grain centre with the ringing part of a sparse
                    // SLOW capture. For a voiced FAST/USER capture, leave the pick behind.
                    const float start=useRegion ? (first+lane*(last-first))*length-.5f*duration :
                        manualLateRead ? .65f*length+lane*std::max(0.f,.35f*length-duration) :
                        .17f*length+lane*std::max(0.f,.69f*length-duration);
                    const double offset=bankAge-start-ph*duration;
                    head.focused=float(offset-length*std::floor(offset/length));
                }
                const double bin=ph*window.size();
                const size_t index=size_t(bin);
                head.weight=window[index]+float(bin-index)*(window[(index+1)%window.size()]-window[index]);
            }
        }
    }
    float mix(float direct,const Delay& bank,int channel,float body,float gain) const {
        if(blend<=0)return direct;
        float sum=0;
        for(const Head& head:heads[channel]){
            float sample;
            if(body<=0)sample=bank.read(head.wide);
            else if(body>=1)sample=bank.read(head.focused)*gain;
            else{
                const float wide=bank.read(head.wide);
                sample=wide+body*(bank.read(head.focused)*gain-wide);
            }
            sum+=head.weight*sample;
        }
        // The held, manually triggered FAST return uses the late part of the bank.
        const float held=manualLateRead ? sum : .5f*sum;
        return direct+blend*(held-direct);
    }
};
