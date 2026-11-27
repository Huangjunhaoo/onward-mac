#include "../src/FreezeEngine.hpp"
#include <cstdio>

int main() {
    onward::freeze::FreezeSidechain sidechain;
    for(int n=0;n<12500;++n) {
        const bool spread=n>=2500 && n<8500;
        const bool left=n%1801==15 || n==189;
        const bool right=n%2203==117 || n==1800;
        const float depth=n<1500 ? .5f : n<8200 ? 1.f : .75f;
        const std::array<double,2> period{n<4000 ? 1801. : 3900.,2203.};
        sidechain.queue(left,right);
        const auto gain=sidechain.tick(spread,period,depth);
        const float row[]={float(left),float(right),float(spread),float(period[0]),
                           float(period[1]),depth,gain[0],gain[1]};
        std::fwrite(row,sizeof(float),8,stdout);
    }
}
