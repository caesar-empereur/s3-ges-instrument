#include "configui/configlvgl.c"
#include "map/sd-browser.h"
#include "wireless/radio.h"
void shot(const char *fmt,...);
void settle(int ms);
int ges_show_type=8;
bool gfx_page_available(int index){return index>=1 && index<=GFX_SCREENS;}
float get_obd_adapter_voltage(void){return 13.8;}
void show_gesture(void){}
void lvgl_menu_slide_begin(bool b){}
void lvgl_ignore_gfx_gesture_until_release(void){}
bool lvgl_set_screen_rotation(uint8_t turns){return true;}
void fps_monitor_set_visible(bool v){}
void beeper_set_enabled(bool b){}
void beeper_set_volume(uint8_t v){}
void beeper_play_click(void){}
void beeper_menu_tick(void){}
int bsp_display_brightness_set(int n){return 0;}
int batmode;
battery_status_t battery_get_status(void){if(batmode)return (battery_status_t){BATTERY_STATE_PRESENT_ESTIMATED,3350,3350,batmode==1?8:2,true,batmode==2,true,false,true,false,batmode+1};return (battery_status_t){BATTERY_STATE_PRESENT_ESTIMATED,4010,4010,82,false,false,true,false,true,false,1};}
bool attitude_get_angles(attitude_angles_t *a){*a=(attitude_angles_t){2.5,-1.3,68};return true;}
bool attitude_zero_current(void){return true;}
bool qmi_remount(void){return true;}
void qmi_diag_get(qmi_diag_t *d){*d=(qmi_diag_t){true,true,true,true,true,{0.02,0.04,0.999},{0.2,-0.1,0.1},32.6,35680};}
static bool recording,online;
bool flight_recorder_start(void){return recording=true;}
void flight_recorder_stop(void){recording=false;}
FlightRecorderStatus flight_recorder_status(void){return recording?(FlightRecorderStatus){true,false,true,false,125,3,12500,0,0,"/flight/imu_001.csv"}:(FlightRecorderStatus){0};}
bool track_recorder_manual_active(void){return recording;}
void track_recorder_set_manual(bool b){recording=b;}
track_status_t track_recorder_status(void){return recording?(track_status_t){TRACK_RECORDING,3,125,"track_001.gpx"}:(track_status_t){0};}
uint32_t track_recorder_interval_seconds(uint8_t i){return ((int[]){5,10,30,60,120,300})[i%6];}
void gps_link_get_status(gps_link_status_t *s){*s=(gps_link_status_t){115200,true,true,44,43,72533,1228,1228,9950,50,true,'A',18,12,16,22.5431,114.0579};}
size_t gps_link_get_recent_lines(char *s,size_t n,uint32_t l){return snprintf(s,n,"$GNRMC,022530.00,A,2232.586,N,11403.474,E,38.9,068.0,221226,,,A\n$GNGGA,022530.00,2232.586,N,11403.474,E,1,18,0.8,36.0,M,0.0,M,,\n$GNVTG,068.0,T,,M,38.9,N,72.0,K,A");}
void elm_diag_read(elm_link_t *l,elm_history_t *h){
 *l=(elm_link_t){true,true,100,esp_timer_get_time()/1000,1,"OBDII","ELM327 v1.5","ISO 15765-4 CAN"};
 if(h)*h=(elm_history_t){5,5,{{"010C","41 0C 25 80"},{"010D","41 0D 48"},{"0105","41 05 80"},{"0142","41 42 35 E8"},{"ATRV","13.8V"}}};
}
void radio_read(bool b,radio_state_t *r){
 *r=(radio_state_t){.status=I18N_RAD_READY,.enabled=true,.count=3,
 .list={{"Instrument-Lab",-43,true},{"Studio-2G",-56,true},{"Guest",-68,false}}};
 if(online){r->status=I18N_RAD_ONLINE;r->connected=true;strcpy(r->peer,b?"OBDII":"Instrument-Lab");strcpy(r->ip,"192.168.1.86");strcpy(r->mac,"02:00:00:00:00:01");}
 if(b){strcpy(r->list[0].name,"OBDII");strcpy(r->list[1].name,"ELM327");strcpy(r->list[2].name,"BLE-GPS");}
}
bool radio_submit(bool b,radio_op_t o,const radio_device_t *d,const char *pw){return true;}
bool sd_browser_init(void){return true;}
static unsigned req;
uint32_t sd_browser_request(const char *p,uint32_t page){return req=1;}
bool sd_browser_take_result(sd_browser_result_t *r){
 if(!req)return false;
 *r=(sd_browser_result_t){1,0,0,{"FAT32",32000000000ULL,12000000000ULL,20000000000ULL},"/sdcard",4,false,{{"map",true},{"flight",true},{"tracks",true},{"track_001.gpx",false,18240}}};
 req=0;return true;
}
bool sd_browser_join_path(const char *p,const char *n,char *o,size_t s){return false;}
void sd_browser_parent_path(char *p){}
void menus(void){
 configlvgl_show_main_immediate();
 for(int c=0;c<CONFIG_CATEGORY_COUNT;c++){
    show_menu_level(-1);scroll_menu_to(c,LV_ANIM_OFF);settle(350);shot("06_main_%02d",c+1);
    show_menu_level(c);
    for(int i=0;i<categories[c].count;i++){
       scroll_menu_to(i,LV_ANIM_OFF);settle(350);shot("07_list_%02d_%02d",c+1,i+1);
       printf("TITLE %d %d %s\n",c+1,i+1,i18n_get(visible_menu_item(i)->title_id));
       open_selected_menu();settle(550);
       if(c==0 && i==3){for(int q=0;q<2;q++){cpu_samples[q].ticks+=100;cpu_samples[q].busy+=q?36:18;}status_update(status_timer);}
       shot("08_config_%02d_%02d",c+1,i+1);
       if(c==0 && (i==1 || i==2)){online=true;settle(300);shot("09_online_%d",i);online=false;settle(300);}
       if(c==4 && i==4){obd_toggle(NULL);settle(100);shot("09_pause");}
       if(c==5 && i==2){for(int k=0;k<4;k++)sd_browser_ui_move(1);sd_browser_ui_confirm();settle(200);shot("09_file");}
       if(c==5 && i<2){recording=true;settle(1300);shot("09_rec_%d",i+1);recording=false;}
       if(c==0 && i==1){extern void password(void);password();settle(250);shot("09_password");}
       lv_screen_load(config_main_screen);show_menu_level(c);
    }
 }
}

void colors(void){
 for(int i=1;i<MENU_THEME_OPTIONS;i++){
    select_theme(i);show_menu_level(-1);scroll_menu_to(2,LV_ANIM_OFF);settle(300);shot("09_theme_%d",i);
 }
}
