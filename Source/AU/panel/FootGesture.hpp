#pragma once
// Two alternative inputs, Z/X or left/right mouse targets. All time
// thresholds except the two 3s save intervals are desktop choices.
struct FootGesture {
    struct One {
        double at=0, last=-10000;
        bool held=false, savedHold=false, consumed=false, momentary=false;
    } feet[2];
    int mask=0,first=0,store=0;
    bool chord=false,hidden=false;
    double paired=0,prior=-10000;
    int alternations=0;
    double selection=-10000;
    bool resetting=false;
    // The manual specifies the gesture, not its timing tolerance.
    bool armed(double t)const{return alternations==6&&t-selection<=4000;}
    void select(int slot,double t){
        if(t-selection>1500 || alternations>=6)alternations=0;
        int expected=(alternations%2)?0:2;
        alternations=slot==expected?alternations+1:(slot==2?1:0);
        selection=t;
    }
    template<class Host> void cancel(Host& h) {
        for(int i=0;i<2;++i)if(feet[i].held)h.lock(i,feet[i].savedHold);
        *this=FootGesture{};
    }
    template<class Host> void poll(Host& h,double now) {
        if(mask==3 && store && now-paired>=3000){
            h.saveTo(store);store=0;prior=-10000;
        }
        if(chord || h.tapActive())return;
        for(int i=0;i<2;++i){
            auto& f=feet[i];
            if(!(mask&(1<<i))||f.held||f.consumed||now-f.at<300||!h.enabled(i))continue;
            f.held=true;f.savedHold=h.locked(i);
            // Decide at the HOLD threshold, just like the edit panel.
            // LATCH edits during a press apply to the next gesture.
            f.momentary=!h.latched();
            h.lock(i,f.momentary?true:!f.savedHold);
        }
    }
    template<class Host> void change(Host& h,int bits,double now){
        if(bits==mask)return;
        poll(h,now);
        const int pushed=bits&~mask, released=mask&~bits;
        if(!mask&&pushed)first=(pushed&1)?0:1;
        for(int i=0;i<2;++i)if(pushed&(1<<i)){
            auto& f=feet[i];f.at=now;f.held=f.consumed=false;
        }
        if(bits==3){
            chord=true;paired=now;
            store=(now-feet[first].at>=3000)?(first?1:2):0;
            resetting=armed(now)&&now-feet[first].at<300;
            alternations=0;
            hidden=!store&&!resetting;
            for(int i=0;i<2;++i){
                auto& f=feet[i];if(f.held)h.lock(i,f.savedHold);
                f.held=false;f.consumed=true;
            }
        }
        if(resetting&&bits==3&&mask!=3)h.resetHidden();
        if(released && chord && mask==3){
            if(!store && hidden && now-paired<300 && now-feet[first].at<500){
                if(now-prior<=600){h.setTap(true);prior=-10000;}
                else prior=now;
            }else prior=-10000;
            hidden=false;store=0;resetting=false;
        }
        for(int i=0;i<2;++i)if(released&(1<<i)){
            auto& f=feet[i];
            // Only consecutive manual releases on this foot make a pair.
            if(!f.held && !f.consumed && !h.tapActive() && h.manualMode()){
                if(now-f.last<300){h.power(i,false);f.last=-10000;}
                else {if(!h.enabled(i))h.power(i,true);h.grab(i);f.last=now;}
            }else{
                f.last=-10000;
                if(f.held){if(f.momentary)h.lock(i,false);f.held=false;}
                else if(!f.consumed){
                    if(h.tapActive()){if(i==0)h.tap();else h.setTap(false);}
                    else h.power(i,!h.enabled(i));
                }
            }
        }
        mask=bits;if(mask==0)chord=false;
    }
    template<class Host> void overrideMix(Host& h){
        auto& f=feet[0];
        if(mask!=1)return;
        if(f.held)h.lock(0,f.savedHold);
        f.consumed=true;f.held=false;
    }
};
