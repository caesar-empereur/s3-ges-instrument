#include "map/map-sd.h"
#undef MAP_SD_RGB565_ROOT
#define MAP_SD_RGB565_ROOT "D:/map/bin/shenzhen-0-17"
// Read the original local tiles. Fall back to national coverage for neighbours.
static FILE *tile_open(const char *path,const char *mode){
 FILE *f=fopen(path,mode);
 if(f || strncmp(path,MAP_SD_RGB565_ROOT,strlen(MAP_SD_RGB565_ROOT)))return f;
 char other[256];snprintf(other,sizeof other,"D:/map/bin/quanguo-11%s",path+strlen(MAP_SD_RGB565_ROOT));
 return fopen(other,mode);
}
#define fopen tile_open
#include "map.inc"
#undef fopen
#include "brand/brand-splash.h"
#include "font/app-font.h"
#include "gesture/gesture-lvgl.h"
#include "gesture/horizon-draw-lvgl.h"
#include "radar/radar.h"
static radar::View preview;
void radar::snapshot(View &v){ v=preview; }
#include "gesture/compass-lvgl.h"
#include "gps/gps-ui-lvgl.h"
#include "speed/speed-ui.h"
#include "speed/obd.h"
#include "configui/configlvgl.h"
#include "configui/config-save.h"
#include "BATTERY/battery-ui.h"
#include "refresh/instrument-panels.h"
#include <cstdarg>
#include <cassert>
extern "C" void menus();
bool map_sd_is_mounted(){return true;}
static bool map_connected;
bool osm_wifi_ready(){return map_connected;}
bool osm_active(const char*){return false;}
bool osm_request(const char*){return false;}
bool osm_complete(){return false;}
bool osm_backoff(){return false;}
bool osm_take(char*,uint16_t**,bool*){return false;}
static float speed=72,rpm=2400;
static obd::Vin::Status vin_demo=obd::Vin::ready;
obd::Vin obd::vehicle_vin(bool){return {vin_demo,"1M8GDM9AXKP042788"};}
obd::Sample obd::snapshot(){
 if(speed<0)return {};
 Sample s{{speed,rpm,88,13.8,76,5.6,1,138,101,0}};
 for(auto &t:s.stamp)t=esp_timer_get_time()/1000;
 s.gear=speed==0?Gear::park:gear_code(speed<80?3:6);s.gear_at=s.stamp[Speed];
 s.online=true;s.trip=64.52;s.bootTrip=32.66;s.driving=2254000;s.accel=7.8;s.brake=3.2;
 return s;
}
alignas(64) static uint16_t buf[480*480];
extern "C" void settle(int ms){for(int t=0;t<ms;t+=20){lv_tick_inc(20);lv_timer_handler();}}
extern "C" void shot(const char *fmt,...){
 char path[180];va_list a;va_start(a,fmt);vsnprintf(path,sizeof path,fmt,a);va_end(a);
 puts(path);lv_obj_invalidate(lv_screen_active());lv_refr_now(nullptr);
 strcat(path,".raw");FILE *f=fopen(path,"wb");fwrite(buf,1,sizeof buf,f);fclose(f);
}
#include "boot.inc"
extern "C" {void colors();extern int batmode;}
int main(int argc,char**argv){
 setbuf(stdout,nullptr);lv_init();auto d=lv_display_create(480,480);
 lv_display_set_buffers(d,buf,nullptr,sizeof buf,LV_DISPLAY_RENDER_MODE_FULL);
 lv_display_set_flush_cb(d,[](lv_display_t *d,const lv_area_t*,uint8_t*){lv_display_flush_ready(d);});
 bool gpsPreview=argc>1 && !strcmp(argv[1],"gps");
 bool panelPreview=argc>1 && !strcmp(argv[1],"panels");
 if(argc>1 && !strcmp(argv[1],"canvases")){
   config_language=0;
   battery_ui_init();
   configlvgl_ui_init();
   auto idle=lv_screen_active();
   static uint16_t compass[480*480];
   for(int cycle=0;cycle<50;++cycle){
     if(!compass_lvgl_draw_at(135,0,0)) return 1;
     compass_lvgl_release_canvas(); // Active canvas must remain valid.
     lv_refr_now(d);
     if(cycle && memcmp(buf,compass,sizeof buf)) return 2;
     memcpy(compass,buf,sizeof buf);
     for(int page:{6,11,10,9}){
       lv_tick_inc(50);
       speed_ui_draw_at(page,speed,0,0);
       speed_ui_release_canvas();
       lv_refr_now(d);
     }
     radar::draw(1000+cycle*100);
     radar::release_canvas();
     lv_refr_now(d);
     lv_screen_load(idle);
     compass_lvgl_release_canvas();
     speed_ui_release_canvas();
     radar::release_canvas();
     lv_refr_now(d);
   }
   puts("50 canvas release/recreate cycles passed");
   return 0;
 }
 if(argc>1 && !strcmp(argv[1],"brand")){
   config_language=argc>2;
   i18n_init((i18n_language_t)config_language);
   brand_splash_show();
   shot(argc>2?"brand_en":"brand_zh");
   return 0;
 }
 if(argc>1 && !strcmp(argv[1],"radar")){
   config_language=argc>2; battery_ui_init();configlvgl_ui_init();
   radar::draw(50); settle(70); shot("offline");
   preview={radar::State::Ready,true,{22.6f,114.1f},100,5,
     {{"CSZ8968",9,10,45,284,12500,0},{"CCA162",-18,14,125,252,9200,0},
      {"CX812",-14,-21,300,327,13400,0},{"CZ303",26,-12,73,246,10500,0},
      {"MU512",-6,31,165,295,17300,0}}};
   radar::draw(320);settle(70);shot("radar");
   if(argc>2 && !strcmp(argv[2],"partial")){
     static uint16_t strip[480*48],actual[480*480];
     static unsigned pixels;
     lv_display_set_buffers(d,strip,nullptr,sizeof strip,LV_DISPLAY_RENDER_MODE_PARTIAL);
     lv_display_set_flush_cb(d,[](lv_display_t *disp,const lv_area_t *a,uint8_t *data){
       int w=a->x2-a->x1+1;
       for(int y=a->y1;y<=a->y2;++y){
         memcpy(buf+y*480+a->x1,data,w*2);
         data+=w*2;
         pixels+=w;
       }
       lv_display_flush_ready(disp);
     });
     lv_obj_invalidate(lv_screen_active());
     lv_refr_now(d);
     unsigned long total=0,differences=0;
     for(int frame=1;frame<=240;++frame){
       pixels=0;
       radar::draw(320+frame*20);
       lv_refr_now(d);
       total+=pixels;
       memcpy(actual,buf,sizeof buf);
       lv_obj_invalidate(lv_screen_active());
       lv_refr_now(d);
       for(int i=0;i<480*480;i++) if(actual[i]!=buf[i]){
         // Clipping at strip boundaries can round a few antialiased edge pixels differently.
         ++differences;
         if(abs((actual[i]>>11)-(buf[i]>>11))<=1 && abs(((actual[i]>>5)&63)-((buf[i]>>5)&63))<=4 &&
            abs((actual[i]&31)-(buf[i]&31))<=2) continue;
         printf("Frame %d differs at %d,%d (%x vs %x)\n",frame,i%480,i/480,actual[i],buf[i]);
         return 1;
       }
     }
     printf("240 frames, %lu minor pixel differences, mean damage %.1f%%\n",differences,100.*total/(240.*480*480));
     return 0;
   }
   preview.gps=false;
   radar::draw(11700);settle(70);shot("ip");
   radar::draw(80000);settle(70);shot("stale");
   preview.count=0;
   preview.stamp=81000;
   for(auto state:{radar::State::Clock,radar::State::Locating,radar::State::Fetching,
                   radar::State::Ready,radar::State::Error,radar::State::Limited}){
     preview.state=state;
     preview.gps=state!=radar::State::Locating;
     radar::draw(preview.stamp+=1100);settle(100);shot("state_%d",int(state));
   }
   return 0;
 }
 config_language=argc>(gpsPreview || panelPreview?2:1)?1:0;
 i18n_init((i18n_language_t)config_language);
 lv_obj_t *boot_bar=nullptr;
 if(!gpsPreview && !panelPreview){
   brand_splash_show();shot("01_boot_logo");
   boot_bar=startup_screen();startup_progress(boot_bar,1,2);shot("01_boot_loading");
 }
 battery_ui_init();configlvgl_ui_init();
 if(boot_bar)system_up_ui_lvgl(boot_bar);

 gps_data_t g{true,true,true,true,10000,true,20,68,36,22.5431,114.0579,68,72,36,39,118,36,118,12,16,"2026-12-22 10:25:30",32.6};
 if(panelPreview){
   using dashboard::Choice;
   ges_show_type=2;
   ges_data_t a{};
   a.roll=18;a.pitch=9;a.yaw=68;
   a.gps_fix_valid=a.gps_speed_valid=a.gps_altitude_valid=1;
   a.gps_latitude=g.latitude;a.gps_longitude=g.longitude;
   a.gps_sat_num=12;a.beidou_sat_num=16;a.air_speed=72;a.air_speed_kont=39;a.altitude=36;a.altitude_feet=118;
   auto attitude=[&](const char *name){
     drawGestureByDataLvgl(ges_layout_type(),a,0,0);settle(100);shot(name);
   };
   assert(ges_layout_type()==2 && !speed_theme_action(2,Choice::up));
   attitude("att2");
   speed_theme_action(2,Choice::open);
   attitude("picker2");
   speed_theme_action(2,Choice::up);
   assert(ges_layout_type()==3 && config_save_get(CONFIG_SAVE_ATTITUDE_TYPE)==2);
   attitude("picker");
   speed_theme_action(2,Choice::accept);
   assert(ges_layout_type()==3 && !ges_layout_preview());
   attitude("att3");
   speed_theme_action(2,Choice::open);
   speed_theme_action(2,Choice::down);
   assert(ges_layout_type()==2);
   speed_theme_action(2,Choice::cancel);
   assert(ges_layout_type()==3 && !ges_layout_preview());
   // Firmware sends attitude frames directly, alternating canvas buffers.
   ges_lvgl_set_direct_present(true);
   auto direct=[&](){
     const uint16_t *pixels=nullptr;
     uint32_t w,h,stride;
     bool drawn=drawGestureByDataLvgl(ges_layout_type(),a,0,0);
     bool dirty=ges_lvgl_take_dirty_frame(&pixels,&w,&h,&stride);
     assert(drawn && dirty && w==480 && h==480 && stride==960);
     return pixels;
   };
   auto plain=direct();
   memcpy(buf,plain,sizeof buf);
   speed_theme_action(2,Choice::open);
   auto overlay=direct();
   assert(memcmp(buf,overlay,sizeof buf)!=0);
   speed_theme_action(2,Choice::down);
   direct();
   speed_theme_action(2,Choice::cancel);
   auto restored=direct();
   assert(!memcmp(buf,restored,sizeof buf));
   // Reconstruct the panel from the strips selected for transfer. Its previous
   // frame differs from the previous contents of the alternating draw canvas.
   horizon_tiles_t prev{};
   unsigned transferred=0;
   for(int i=0;i<96;i++){
     a.roll=(i*7)%180-90;
     a.pitch=(i*3)%80-40;
     a.yaw=(i/5*29)%360;
     a.gps_fix_valid=a.gps_speed_valid=a.gps_altitude_valid=(i/24)%2;
     a.air_speed=i<48?0:i/9;
     a.altitude=i<48?0:1200-i/7;
     a.attitude_status=i%19==3?1:0;
     ges_lvgl_set_overlay_text(i%13<5?"39 FPS":"");
     auto frame=direct();
     if(i==4 || i==30){
       FILE *fp=fopen(i==4?"att_fps.raw":"att_live.raw","wb");
       assert(fp);fwrite(frame,1,sizeof buf,fp);fclose(fp);
     }
     auto tiles=gesture_tiles_for(frame);
     assert(tiles && (tiles->groups&HORIZON_WINDOW));
     for(int r=0;r<40;r++){
       uint32_t dirty=HORIZON_ALL & ~horizon_same(tiles,&prev,r);
       if(!dirty) continue;
       int left=16*__builtin_ctz(dirty);
       int right=16*(32-__builtin_clz(dirty));
       transferred+=12*(right-left);
       for(int y=r*12;y<r*12+12;y++)
         memcpy(buf+480*y+left,frame+480*y+left,2*(right-left));
     }
     assert(!memcmp(buf,frame,sizeof buf));
     prev=*tiles;
     if(getenv("GS3_DUMP")){
       FILE *out=fopen("gs3-sequence.raw",i?"ab":"wb");
       assert(out);
       fwrite(frame,1,sizeof buf,out);
       fclose(out);
     }
   }
   printf("GS3: %u of %u pixels transferred\n",transferred,96*480*480);
   ges_lvgl_set_direct_present(false);
   ges_show_type=11;
   auto obdPage=[](const char *name){
     for(int k=0;k<18;k++){lv_tick_inc(50);speed_ui_draw_at(11,speed,0,0);}
     settle(100);shot(name);
   };
   obdPage("obd");
   speed_theme_touch(11,80,400,0,0);settle(100);shot("vin");
   speed_theme_touch(11,240,294,0,0);
   for(auto status:{obd::Vin::offline,obd::Vin::reading,obd::Vin::failed}){
     vin_demo=status;
     speed_theme_touch(11,80,400,0,0);settle(100);shot("vin_%d",int(status));
     speed_theme_touch(11,240,294,0,0);
   }
   vin_demo=obd::Vin::ready;
   speed_theme_touch(11,240,400,0,-400);obdPage("details");
   panels::toggle(true);panels::status(a,g,esp_timer_get_time()/1000);settle(350);shot("drawer");
   speed=-1;a.attitude_status=2;
   panels::status(a,{},esp_timer_get_time()/1000+1000);settle(100);shot("drawer_empty");
   panels::toggle(false);settle(350);
   a.g_valid=true;a.g_right=.36f;a.g_forward=.21f;
   panels::draw_g(a,2000);settle(120);shot("g_meter");
   a.g_valid=false;panels::draw_g(a,2300);settle(100);shot("g_empty");
   return 0;
 }
 if(gpsPreview){
   config_speed_unit=KMH;config_altitude_unit=METER;
   ges_show_type=5;g.altitude=1286;gps_ui_draw_at(g,0,0);settle(150);shot("gps");
   gps_ui_draw_at({},0,0);settle(150);shot("gps_empty");
   ges_show_type=14;elevation_draw_at(&g,0,0);settle(150);shot("alt_empty");
   for(int i=0;i<=120;i++){
     g.altitude=1000+2*i+30*sin(i*.21)+12*sin(i*.64)+44*sin(i*.09);
     elevation_sample(&g,i*30000u);
   }
   elevation_draw_at(&g,0,0);settle(150);shot("alt");
   for(int h:{9,86,8888,-430,30000}){
     g.altitude=h;elevation_draw_at(&g,0,0);settle(150);shot("alt_%d",h);
   }
   g.fix_valid=false;elevation_draw_at(&g,0,0);settle(150);shot("alt_nofix");
   return 0;
 }
 for(int p:{8,2})for(int i:{0,1,2,3,4}){
   ges_show_type=p;ges_data_t a{};a.roll=i==1?18:i==2?-23:0;a.pitch=i==1?9:i==2?-12:0;a.yaw=68;
   a.gps_fix_valid=a.gps_speed_valid=a.gps_altitude_valid=1;a.gps_latitude=g.latitude;a.gps_longitude=g.longitude;
   a.gps_sat_num=12;a.beidou_sat_num=16;a.ground_speed=a.air_speed=72;a.air_speed_kont=39;a.altitude=36;a.altitude_feet=118;
   if(i>=3)a.attitude_status=i-2;drawGestureByDataLvgl(p,a,0,0);settle(100);shot("02_att_%d_%d",p,i);
 }
 ges_show_type=4;compass_lvgl_set_heading_status(true,true,true);
 for(int a:{0,68,225}){compass_lvgl_draw_at(a,0,0);settle(100);shot("02_compass_%03d",a);}
 compass_lvgl_set_heading_status(false,false,false);compass_lvgl_draw_at(135,0,0);settle(100);shot("02_imu");
 ges_show_type=5;gps_ui_draw_at({},0,0);settle(100);shot("02_gps_0");
 gps_ui_draw_at(g,0,0);settle(100);shot("02_gps_1");
 config_speed_unit=KMH;config_altitude_unit=FEET;gps_ui_draw_at(g,0,0);settle(150);shot("02_gps_2");
 config_altitude_unit=METER;gps_ui_draw_at(g,0,0);settle(150);shot("02_gps_3");config_speed_unit=KNOT;
 {
 for(int p:{6,9,10,11,12}){
   ges_show_type=p;
   for(int r=0;r<(p==6?3:1);r++){
     config_speed_range=r;
     for(int t=0;t<(p<=10?3:1);t++){
       if(t){speed_theme_action(p,dashboard::Choice::open);speed_theme_action(p,dashboard::Choice::down);speed_theme_action(p,dashboard::Choice::accept);}
       for(int i=0;i<=(p<=10?4:0);i++){
          speed=p==6?(60<<r)*i:p==9||p==10?40*i:72;rpm=p==9?1750*i:p<=10?1000*i:2400;
          for(int k=0;k<18;k++){lv_tick_inc(50);speed_ui_draw_at(p,speed,0,0);}
          settle(100);shot("03_dash_%02d_%d_%d_%d",p,r,t,i);
          if(p==11){
             speed_theme_touch(p,80,400,0,0);settle(100);shot("03_vin");
             speed_theme_touch(p,240,294,0,0);
          }
          if(i==2 && r==0){speed_theme_action(p,dashboard::Choice::open);settle(150);shot("04_picker_%02d_%d",p,t);speed_theme_action(p,dashboard::Choice::cancel);}
       }
     }
     if(p==6){speed_theme_action(p,dashboard::Choice::open);speed_theme_action(p,dashboard::Choice::down);speed_theme_action(p,dashboard::Choice::accept);}
   }
 }
 speed=135;rpm=4200;
 for(int k=0;k<4;k++){lv_tick_inc(100);speed_ui_draw_at(12,speed,0,0);}shot("03_alarm");
 speed=-1;rpm=0;for(int p:{6,9,10,11,12}){
   ges_show_type=p;for(int k=0;k<4;k++){lv_tick_inc(100);speed_ui_draw_at(p,speed,0,0);}shot("03_empty_%d",p);
 }
 }
 config_speed_range=0;ges_show_type=7;
 for(int z=0;z<=17;z++){
   map_ui_set_zoom(z);map_ui_set_heading(68);
   for(int i=0;i<20;i++){lv_tick_inc(100);map_ui_draw_at(g,0,0);}
   settle(100);shot("05_map_%02d",z);
 }
 for(int i=5;i<=7;i++){map_ui_set_control_active(i);settle(120);shot("05_button_%d",i);}
 map_ui_set_control_active(0);map_ui_pan_by_pixels(80,60);for(int i=0;i<20;i++){lv_tick_inc(100);map_ui_draw_at(g,0,0);}shot("05_pan");
 map_ui_center_on_gps();
 map_ui_draw_at({},0,0);settle(120);shot("05_nofix");
 map_connected=true;
 for(int z=17;z<=25;z++){
   map_ui_set_zoom(z);
   for(int i=0;i<20;i++){lv_tick_inc(100);map_ui_draw_at(g,0,0);}
   settle(100);shot("05_online_%02d",z);
 }
 menus();colors();
 battery_ui_plug_tick(true,500);settle(100);shot("10_plug");battery_ui_plug_tick(false,0);
 for(batmode=1;batmode<=2;batmode++){settle(400);shot("10_warn_%d",batmode);}
 batmode=0;battery_ui_power_frame(true,245);settle(100);shot("10_power");puts("done");
}
