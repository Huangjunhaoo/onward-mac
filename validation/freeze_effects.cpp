#include "../src/FreezeEngine.hpp"
#include <cstdio>
#include <cstdlib>
int main(int argc,char**argv) {
    if(argc!=4)return 2;
    const int mode=std::atoi(argv[1]);
    const bool spread=std::atoi(argv[2])!=0;
    const float eq=std::atof(argv[3]);
    constexpr int period=4000;
    onward::freeze::FreezeEffects e;
    e.direct=mode==0?0.f:mode==2?.5f:1.f;e.level=mode==2?1.5f:1.f;
    e.eq=eq;
    e.depth=mode==0?.2f+.78f*period/32767.f:mode==2?.2f:.05f+.95f*period/32767.f;
    e.rate=mode==2?.0001f:float(3.141592653589793/((mode==0?2.:4.)*period));
    const float init[]={e.depth,e.rate,e.direct,e.level}; std::fwrite(init,sizeof(float),4,stdout);
    for(int i=0;i<5100;++i) {
        onward::freeze::Stereo input{float((i*17)%251-125)/500.f,float((i*3)%113-56)/400.f};
        const auto y=e.tick(input,mode,period,spread,eq);
        std::fwrite(input.data(),sizeof(float),2,stdout);std::fwrite(y.data(),sizeof(float),2,stdout);
    }
}
