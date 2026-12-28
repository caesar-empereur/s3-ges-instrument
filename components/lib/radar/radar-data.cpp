#include "radar.h"
#include "cJSON.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <algorithm>

namespace radar {
bool valid(Point p){
    return fabsf(p.lat)<=90 && fabsf(p.lon)<=180;
}
static double number(const cJSON *item,const char *key){
    auto n=cJSON_GetObjectItemCaseSensitive(item,key);
    return cJSON_IsNumber(n) && std::isfinite(n->valuedouble) ? n->valuedouble : NAN;
}
static Point coords(const cJSON *item,const char *lat,const char *lon){
    return {(float)number(item,lat),(float)number(item,lon)};
}
// Cap nesting before cJSON recursion, including unexpected service error bodies.
static bool shallow(const char *s){
    int depth=0;
    bool quoted=false;
    for(;*s;s++){
        if(quoted && *s=='\\' && s[1]) ++s;
        else if(*s=='"') quoted=!quoted;
        else if(!quoted){
            if(*s=='{' || *s=='[') { if(++depth>8) return false; }
            if(*s=='}' || *s==']') { if(--depth<0) return false; }
        }
    }
    return !depth && !quoted;
}
bool locate(const char *json,Point &p){
    if(!shallow(json)) return false;
    auto root=cJSON_Parse(json);
    p=coords(root,"latitude","longitude");
    cJSON_Delete(root);
    return valid(p);
}
static void insert(View &v,const cJSON *item){
    Point p=coords(item,"lat","lon");
    double alt=number(item,"alt_baro");
    auto ground=cJSON_GetObjectItemCaseSensitive(item,"alt_baro");
    if(!valid(p) || cJSON_IsString(ground)) return;
    if(!std::isfinite(alt)) alt=number(item,"alt_geom");
    double age=number(item,"seen_pos");
    if(!std::isfinite(age)) age=number(item,"seen");
    if(!(age>=0 && age<60)) return;
    Plane f{};
    f.east=remainderf(p.lon-v.center.lon,360)*111.32f*cosf(v.center.lat*0.017453293f);
    f.north=(p.lat-v.center.lat)*111.32f;
    auto range=[](const Plane &a){return a.east*a.east+a.north*a.north;};
    float d=range(f);
    if(d>radius*radius) return;
    f.age=age;
    double track=number(item,"track"),speed=number(item,"gs");
    f.track=track>=0 && track<=360 ? track : NAN;
    f.knots=speed>=0 && speed<1500 ? speed : NAN;
    f.feet=alt>=-2000 && alt<=100000 ? alt : NAN;
    for(auto key:{"flight","r","hex"}){
        const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item,key));
        int n=0;
        for(;s && *s && n<9;s++){
            char c=*s;
            if(c>='a' && c<='z') c-=32;
            if((c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-') f.id[n++]=c;
        }
        if(n) break;
    }
    if(!f.id[0]) return;
    int at=0;
    while(at<v.count && range(v.planes[at])<=d) ++at;
    if(at>=capacity) return;
    if(v.count<capacity) ++v.count;
    for(int i=v.count-1;i>at;--i) v.planes[i]=v.planes[i-1];
    v.planes[at]=f;
}
// Parse one aircraft at a time rather than materializing the entire feed.
bool parse(const char *json,View &v,double epoch){
    v.count=0;
    if(!shallow(json) || !valid(v.center)) return false;
    const char *p=strstr(json,"\"ac\"");
    if(!p) return false;
    p+=4;
    auto skip=[&](){while(*p && *p<=' ') ++p;};
    skip(); if(*p++!=':') return false;
    skip(); if(*p++!='[') return false;
    skip();
    while(*p!=']'){
        if(*p!='{') return false;
        const char *end=nullptr;
        auto item=cJSON_ParseWithOpts(p,&end,0);
        if(!item) return false;
        insert(v,item);
        cJSON_Delete(item);
        p=end; skip();
        if(*p==']') break;
        if(*p++!=',') return false;
        skip();
    }
    const char *stamp=strstr(json,"\"now\"");
    if(!stamp || !(stamp=strchr(stamp,':'))) return false;
    double now=strtod(stamp+1,nullptr);
    if(now>1e11) now/=1000;
    if(!std::isfinite(now) || fabs(epoch-now)>90) return false;
    for(int i=0;i<v.count;i++) v.planes[i].age+=std::max(0.,epoch-now);
    return true;
}
}
