#include "radar.h"
#include "lvgl.h"
#include "../font/app-font.h"
#include "../i18n/i18n.h"
#include <cmath>
#include <cstdlib>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "../lvgl/fps-monitor.h"
#endif
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace radar {
namespace {
constexpr int cx=240,cy=240,R=219;
constexpr float rad=0.017453293f;
constexpr unsigned mint=0x7bffac,bright=0xd7ffe3,grid=0x165039;
#ifdef ESP_PLATFORM
#define RADAR_ALLOC(n) heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)
#else
#define RADAR_ALLOC(n) malloc(n)
#endif
using P=lv_point_precise_t;
lv_obj_t *screen,*dial;
uint16_t *pixels,*background;
float angle=45;
bool pending;
struct Target {
    P pos,label;
    char id[10];
    float track;
};
struct Scene {
    State state;
    Point center;
    bool gps;
    int count;
    Target targets[capacity];
    char height[20],speed[20];
};
Scene scene{};

static P point(float x,float y){return {(lv_value_precise_t)lroundf(x),(lv_value_precise_t)lroundf(y)};}
static P polar(float a,float r){return point(cx+r*sinf(rad*a),cy-r*cosf(rad*a));}
static void line(lv_layer_t *l,P a,P b,unsigned col,int w=1){
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1=a; d.p2=b; d.width=w; d.color=lv_color_hex(col);
    lv_draw_line(l,&d);
}
static void circle(lv_layer_t *l,int r,unsigned col,int width=1){
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center={cx,cy}; d.start_angle=0; d.end_angle=360;
    d.radius=r; d.width=width; d.color=lv_color_hex(col);
    lv_draw_arc(l,&d);
}
static void text(lv_layer_t *l,int x,int y,const char *s,unsigned col,const lv_font_t *font=&lv_font_montserrat_14){
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font=font; d.color=lv_color_hex(col); d.text=s; d.text_local=1;
    d.align=LV_TEXT_ALIGN_CENTER;
    lv_point_t size;
    lv_text_get_size(&size,s,font,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    int width=size.x+4;
    lv_area_t area={x-width/2,y-font->line_height/2,x+width/2,y+font->line_height/2};
    lv_draw_label(l,&d,&area);
}
static void aircraft(lv_layer_t *l,P p,float a,unsigned col){
    if(!std::isfinite(a)){
        line(l,point(p.x-2,p.y),point(p.x+3,p.y),col,5);
        return;
    }
    float dx=sinf(a*rad),dy=-cosf(a*rad);
    auto at=[&](int f,int s){return point(p.x+f*dx-s*dy,p.y+f*dy+s*dx);};
    line(l,at(-8,0),at(10,0),col,3);
    for(int side:{-1,1}){
        line(l,at(3,0),at(-2,9*side),col,3);
        line(l,at(-5,0),at(-8,4*side),col,2);
    }
}
static void gridLayer(lv_layer_t *l){
    P origin=point(cx,cy);
    for(int i=1;i<=4;i++) circle(l,R*i/4,i==4?0x36b873:0x216448,i==4?3:2);
    for(int a=0;a<360;a+=5){
        if(a%45==0) line(l,origin,polar(a,R),grid);
        line(l,polar(a,R+1),polar(a,R+(a%30?5:10)),a%30?grid:mint,a%30?1:2);
    }
    for(int i=1;i<4;i++){
        char km[5]; snprintf(km,sizeof km,"%d",i*10);
        text(l,cx+R*i/4,cy+11,km,0x75c094);
    }
    for(int i=0;i<4;i++){
        auto p=polar(i*90,200);
        text(l,p.x,p.y,("N\0E\0S\0W")+2*i,mint,&lv_font_montserrat_18);
    }
}
static void damage(int x,int y,int w,int h){
    lv_area_t a={x-w,y-h,x+w,y+h};
    lv_obj_invalidate_area(screen,&a);
}
static void damageTarget(const Target &t){
    damage(t.pos.x,t.pos.y,14,14);
    if(t.label.x) damage(t.label.x,t.label.y,54,12);
}
static void sample(uint32_t now){
    static View v;
    static Scene next;
    snapshot(v);
    next={};
    const float elapsed=fmaxf(0,(int32_t)(now-v.stamp)*.001f);
    if(v.state==State::Ready && elapsed>60) v.state=State::Error;
    next.state=v.state;
    next.gps=v.gps;
    next.center=v.center;
    int count=0,labels=0;
    P used[4];
    const Plane *first=nullptr;
    if(v.state==State::Ready) for(int i=0;i<v.count;i++){
        auto &f=v.planes[i];
        float age=elapsed+f.age;
        if(age>75) continue;
        float east=f.east,north=f.north;
        if(std::isfinite(f.track) && std::isfinite(f.knots)){
            float km=f.knots*.000514444f*fminf(age,40);
            east+=km*sinf(f.track*rad); north+=km*cosf(f.track*rad);
        }
        if(east*east+north*north>radius*radius) continue;
        P p=point(cx+east*R/radius,cy-north*R/radius);
        if(!first) first=&f;
        Target &t=next.targets[count++];
        t.pos=p;
        t.track=f.track;
        memcpy(t.id,f.id,sizeof t.id);
        if(labels<4){
            P pos=point(p.x+(p.x<cx?50:-50),p.y+(p.y<cy?13:-13));
            bool clear=true;
            for(int j=0;j<labels;j++)
                if(abs(pos.x-used[j].x)<90 && abs(pos.y-used[j].y)<19) clear=false;
            if(clear){
                used[labels++]=pos;
                t.label=pos;
            }
        }
    }
    next.count=count;
    if(first){
        strcpy(next.height,"--");
        strcpy(next.speed,"--");
        if(std::isfinite(first->feet)) snprintf(next.height,sizeof next.height,"%.0f m",first->feet*.3048);
        if(std::isfinite(first->knots)) snprintf(next.speed,sizeof next.speed,"%.0f km/h",first->knots*1.852);
    }
    if(next.state!=scene.state || next.gps!=scene.gps || next.count!=scene.count ||
       strcmp(next.height,scene.height) || strcmp(next.speed,scene.speed) ||
       strcmp(next.targets[0].id,scene.targets[0].id)){
        damage(240,440,240,40);
        damage(411,61,69,39);
    }
    if(next.center.lat!=scene.center.lat || next.center.lon!=scene.center.lon ||
       next.state!=scene.state || next.gps!=scene.gps) damage(65,60,65,43);
    for(int i=0;i<count || i<scene.count;i++){
        auto &a=scene.targets[i],&b=next.targets[i];
        if(memcmp(&a,&b,sizeof a)){
            if(i<scene.count) damageTarget(a);
            if(i<count) damageTarget(b);
        }
    }
    scene=next;
}
// Rasterize the moving wedge into the cached dial. Both cross products
// advance by addition along a row. Their ratio gives a smooth angular fade.
static void sweep(const lv_area_t &a){
    if(!background) return;
    constexpr int scale=4096,limit=(R-3)*(R-3);
    const int headX=lroundf(sinf(angle*rad)*scale), headY=-lroundf(cosf(angle*rad)*scale);
    const int tailX=lroundf(sinf((angle-32)*rad)*scale), tailY=-lroundf(cosf((angle-32)*rad)*scale);
    int width=a.x2-a.x1+1;
    for(int y=a.y1;y<=a.y2;y++){
        int dy=y-cy,dx=a.x1-cx;
        int h=dx*headY-dy*headX,t=dy*tailX-dx*tailY;
        int r2=dx*dx+dy*dy;
        int offset=y*480+a.x1;
        auto dst=pixels+offset;
        auto src=background+offset;
        for(int i=0;i<width;i++){
            unsigned c=src[i];
            if(h>=0 && t>0 && r2<=limit){
                unsigned glow=(unsigned)(t*27)/(h+t);
                // The dial's brightest ticks lie outside the sweep. Saturate
                // labels and rings to keep their original colors legible.
                unsigned g=((c>>5)&63)+glow,b=(c&31)+(glow>>2);
                c=(c&0xf800)|((g>63?63:g)<<5)|(b>31?31:b);
            }
            dst[i]=c;
            h+=headY; t-=tailY;
            r2+=2*dx+1; ++dx;
        }
    }
}
static void render(lv_event_t *e){
    auto l=lv_event_get_layer(e);
    pending=false;
    if(!dial) gridLayer(l);
    P origin=point(cx,cy);
    line(l,origin,polar(angle,R-2),0x36ff87,2);
    circle(l,6,bright,3);
    auto &v=scene;
    for(int i=0;i<v.count;i++){
        auto &t=v.targets[i];
        unsigned col=i?mint:0xffdb78;
        aircraft(l,t.pos,t.track,col);
        if(t.label.x) text(l,t.label.x,t.label.y,t.id,col);
    }
    text(l,83,26,i18n_get(I18N_PAGE_RADAR),bright,&app_font_22);
    if(v.gps) text(l,422,49,"GPS",mint,&app_font_22);
    char buf[72];
    if(v.state==State::Ready){
        int digits=v.gps?3:1;
        snprintf(buf,sizeof buf,"%.*f %c",digits,fabsf(v.center.lat),v.center.lat<0?'S':'N');
        text(l,63,49,buf,0x89d6ab);
        snprintf(buf,sizeof buf,"%.*f %c",digits,fabsf(v.center.lon),v.center.lon<0?'W':'E');
        text(l,55,68,buf,0x89d6ab);
    }
    text(l,427,v.gps?71:49,"40 KM",mint);
    snprintf(buf,sizeof buf,"%02d",v.count);
    text(l,39,421,buf,bright,&lv_font_montserrat_18);
    if(v.count){
        text(l,69,451,v.targets[0].id,0xffdf98,&lv_font_montserrat_18);
        text(l,422,430,v.height,0xffdf98,&lv_font_montserrat_18);
        text(l,408,455,v.speed,0xffdf98,&lv_font_montserrat_18);
    }else{
        constexpr i18n_text_id_t status[]={I18N_RADAR_WIFI,I18N_RADAR_TIME,I18N_RADAR_SEARCH,
           I18N_RADAR_SEARCH,I18N_RADAR_EMPTY,I18N_RADAR_FAILURE,I18N_RADAR_LIMIT};
        text(l,cx,421,i18n_get(status[(int)v.state]),bright,&app_font_22);
    }
}
} // namespace
void release_canvas(){
    if(!screen || lv_screen_active()==screen) return;
    lv_obj_delete(screen);
    screen=dial=nullptr;
    free(background);
    free(pixels);
    background=pixels=nullptr;
    pending=false;
}
void draw(uint32_t now){
    static uint32_t tick,report;
    if(!screen){
        screen=lv_obj_create(nullptr);
        lv_obj_set_style_bg_color(screen,lv_color_hex(0x03130e),0);
        lv_obj_remove_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
        // Rasterize the dial once. Without PSRAM use the same clipped drawing path.
        pixels=static_cast<uint16_t*>(RADAR_ALLOC(480*480*2));
        if(pixels){
            dial=lv_canvas_create(screen);
            lv_canvas_set_buffer(dial,pixels,480,480,LV_COLOR_FORMAT_RGB565);
            lv_canvas_fill_bg(dial,lv_color_hex(0x03130e),LV_OPA_COVER);
            lv_layer_t layer;
            lv_canvas_init_layer(dial,&layer);
            gridLayer(&layer);
            lv_canvas_finish_layer(dial,&layer);
            background=static_cast<uint16_t*>(RADAR_ALLOC(480*480*2));
            if(background) memcpy(background,pixels,480*480*2);
        }
        lv_obj_add_event_cb(screen,render,LV_EVENT_DRAW_POST,nullptr);
    }
    bool entered=lv_screen_active()!=screen;
    if(entered) lv_screen_load(screen);
    else if((pending && now-tick<100) || now-tick<16) return;
    if(entered || now-report>=250){
        sample(now);
        report=now;
    }
    // Carry short delays across frames, discarding pauses on page transitions.
    static float debt;
    constexpr int maxStep=4;
    if(entered || now-tick>150) debt=0;
    else debt=fminf(12.f,debt+(now-tick)*(360.f/3000));
    float step=fminf(maxStep,debt);
    debt-=step;
    angle+=step;
#ifdef ESP_PLATFORM
    static uint32_t lastTurn;
    if(entered) lastTurn=0;
    if(angle>=360){
        if(lastTurn && fps_monitor_is_visible()) ESP_LOGI("radar","turn=%u ms",unsigned(now-lastTurn));
        lastTurn=now;
    }
#endif
    if(angle>=360) angle-=360;
    tick=now;
    pending=true;
    // Bound the swept sector including the previous tail and cardinal extrema.
    lv_area_t a={cx,cy,cx,cy};
    for(int i=0;i<=32+maxStep;i+=2){
        P p=polar(angle-i,R);
        if(p.x<a.x1) a.x1=p.x;
        if(p.x>a.x2) a.x2=p.x;
        if(p.y<a.y1) a.y1=p.y;
        if(p.y>a.y2) a.y2=p.y;
    }
    a.x1-=4; a.y1-=4; a.x2+=4; a.y2+=4;
    sweep(a);
    lv_obj_invalidate_area(screen,&a);
}
}
