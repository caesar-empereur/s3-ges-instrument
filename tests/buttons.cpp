#include "../components/lib/button/button-input.h"
#include "../components/lib/wireless/muzhten.h"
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

namespace {
using muzhten::Key;
constexpr uint8_t fullName[]={'M','U','Z','H','T','E','N',0};
constexpr uint8_t otherName[]={'M','U','Z','H','T','E','n'};
static_assert(muzhten::matches(fullName,7,true));
static_assert(!muzhten::matches(fullName,7,false));
static_assert(!muzhten::matches(fullName,6,true));
static_assert(!muzhten::matches(fullName,8,true));
static_assert(!muzhten::matches(otherName,7,true));
static_assert(!muzhten::matches(nullptr,7,true));
template<int N>
constexpr bool stroke(const uint32_t (&packets)[N],Key expected) {
    muzhten::Decoder decoder;
    int count=0;
    uint32_t t=0xffffffb0u;
    for(auto v:packets) {
        uint8_t p[]={uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)};
        auto k=decoder.feed(p,t);
        if(k!=Key::none && (++count>1 || k!=expected)) return false;
        t+=40;
    }
    return count==(expected==Key::none?0:1);
}
// Captured report 1 sequences, including duplicate release and hover.
static_assert(stroke({0x032c0130,0x0318e12a,0x032ca120,0x03186116,0x032c210c,0x00180107,0x00180107},Key::down));
static_assert(stroke({0x0318010d,0x03184112,0x0318c11c,0x03184127,0x0322c131,0x00180137,0x00220137},Key::up));
static_assert(stroke({0x032c811c,0x002c811c},Key::center));
static_assert(stroke({0x02966018,0x03960019,0x03c66018,0x03366118,0x03c20119,0x02c26118,0x00c26118},Key::none));
static_assert(stroke({0x03525132,0x02525132,0x00b55132},Key::none));
static_assert(stroke({0x02526118,0x02520119,0x03526118,0x03366118,0x03c66018,0x03320019,0x02326018,0x00326018},Key::none));
static_assert(stroke({0x032c811c},Key::none));
constexpr bool wideStroke(uint8_t flags,int x,int start,int end,Key expected,unsigned duration=120) {
    muzhten::Decoder d;
    uint8_t p[10]={0,uint8_t(x),uint8_t(x>>8),uint8_t(start),uint8_t(start>>8),4,0,4,0x90,3};
    if(d.wide(p,0)!=Key::none) return false;
    p[0]=flags;
    if(d.wide(p,20)!=Key::none) return false;
    p[0]=0; p[3]=uint8_t(end); p[4]=uint8_t(end>>8);
    return d.wide(p,20+duration)==expected && d.wide(p,40+duration)==Key::none;
}
static_assert(wideStroke(3,1024,0x390,0x1090,Key::up));
static_assert(wideStroke(3,1024,0x890,0x20,Key::down));
static_assert(wideStroke(0x83,0x4f0,0x780,0x780,Key::center));
static_assert(wideStroke(3,1024,0x390,0x1090,Key::none,600));
static_assert(wideStroke(3,1024,0x390,0x590,Key::none));
constexpr bool remoteClicks(int second,Action expected) {
    muzhten::Buttons buttons;
    int count=0;
    for(int i=0;i<1000;i+=5){
        Key k=i==0 || i==second?Key::center:i==-second?Key::reset:Key::none;
        auto a=buttons.sample(k,0xffffff90u+i);
        if(a!=Action::none && (++count>1 || a!=expected)) return false;
    }
    return count==(expected==Action::none?0:1);
}
static_assert(remoteClicks(0,Action::confirm));
static_assert(remoteClicks(220,Action::back));
static_assert(remoteClicks(-100,Action::none));
static_assert(muzhten::Buttons{}.sample(Key::up,0)==Action::left);
static_assert(muzhten::Buttons{}.sample(Key::down,0)==Action::right);
}
