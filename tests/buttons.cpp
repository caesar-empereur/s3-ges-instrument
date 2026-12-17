#include "../components/lib/button/button-input.h"
using namespace board_keys;
constexpr bool check(uint32_t base,int second,Action expected) {
    Power p;
    int count=0;
    for(int i=0;i<1600;i+=5) {
        bool high=(i==5 || (i>=15 && i<(second==-1?1000:100)) ||
                   (second>0 && i>=second && i<second+75));
        auto a=p.sample(high,base+i);
        if(a!=Action::none) {
            if(a!=expected) return false;
            count++;
        }
    }
    return count==(expected==Action::none?0:1);
}
static_assert(check(0,0,Action::confirm));
static_assert(check(0,225,Action::back));
static_assert(check(0,-1,Action::none));
static_assert(check(0xffffff00u,250,Action::back));
static_assert(check(0xffffff00u,0,Action::confirm));
constexpr bool sides() {
    Contact c;
    int count=0;
    for(int i=0;i<1200;i+=5)
        if(c.update(i==5 || (i>=15 && i<800) || i>=900,i) && c.down) count++;
    return count==2;
}
static_assert(sides());
