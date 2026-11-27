#pragma once

// Shared post routine 0x080014e8, evaluated at the Freeze engine clock.
// Controls are decoded upstream. Keep its ring and filter history across edits.
struct FreezeEffects {
    std::array<std::array<float,4096>,2> ring{};
    std::array<float,2> low1{},low2{},high1{},high2{};
    float u=0,v=-1;
    float depth=0,rate=0,eq=.5f,direct=1,level=1;
    int write=0;
    // 0x080047b4 / 0x08004bd2. Product samples already include the
    // clean branch gain of three; normalize to that branch at the boundary.
    static float drive(float sample,float amount) {
        const float pre=3.f+60.f*amount;
        const float blend=std::min(1.f,pre-3.f);
        const float trim=1.f/(1.f+9.f*(1.f-(1.f-amount)*(1.f-amount)));
        const double z=double(sample)*pre/3.;
        const double shaped=std::abs(z)>.001 ? 1./std::tanh(z)-1./z : std::tanh(z/3.);
        return float(z+blend*(3.*trim*shaped-z));
    }
    Stereo tick(Stereo x,int mode,int period,bool spread,float targetEq) {
        constexpr double pi=3.141592653589793;
        const float amplitude=mode==0 ? .2f+.78f*period/32767.f : mode==2 ? .2f : .05f+.95f*period/32767.f;
        const float speed=mode==2 ? .0001f : float(pi/((mode==0 ? 2. : 4.)*period));
        depth+=.001f*(amplitude-depth);rate+=.001f*(speed-rate);
        u=std::fma(rate,v,u);v=std::fma(-rate,u,v);
        const float k=mode==2 ? .5f : mode==0 ? 0.f : 1.f;
        const float vol=mode==2 ? 1.5f : 1.f;
        direct+=.001f*(k-direct);level+=.001f*(vol-level);
        eq+=.001f*(targetEq-eq);
        const float a=eq>=.5f ? 1.f : .2f+.8f*(2.f*eq)*(2.f*eq);
        const float b=eq<=.5f ? 0.f : .5f*(2.f*eq-1.f)*(2.f*eq-1.f);
        for(int ear=0;ear<2;++ear) {
            ring[ear][write]=x[ear];
            const double amount=.05*double(depth);
            const float excursion=float(std::fma(double(ear && spread ? v : u),amount,amount));
            const float distance=std::fma(4075.f,excursion,20.f);
            const int n=int(distance);
            const int i=(write+1-n)&4095;
            const float first=ring[ear][(i+1)&4095];
            const float delayed=first+(distance-n)*(ring[ear][i]-first);
            const float z=direct==1.f ? x[ear] : delayed+direct*(x[ear]-delayed);
            if(a==1.f){low1[ear]=low2[ear]=z;}else{
                low1[ear]+=a*(z-low1[ear]);low2[ear]+=a*(low1[ear]-low2[ear]);
            }
            high1[ear]+=b*(low2[ear]-high1[ear]);high2[ear]+=b*(high1[ear]-high2[ear]);
            x[ear]=(low2[ear]-high2[ear])*(1.f+2.f*std::abs(eq-.5f))*level;
        }
        write=(write+1)&4095;
        return x;
    }
};
