#include "configui/configlvgl.c"
#include "map/sd-browser.h"
#include "wireless/radio.h"
void shot(const char *fmt,...);
void settle(int ms);
int ges_show_type=8;
bool gfx_page_available(int index){return index>=0 && index<12 && index!=10;}
void gfx_release_disabled_canvases(void){}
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
static bool zero_ok=true, sensors_online=true;
bool attitude_zero_current(void){return zero_ok;}
bool qmi_remount(void){return true;}
void qmi_diag_get(qmi_diag_t *d){*d=(qmi_diag_t){true,true,true,{0.02,0.04,0.999},{0.2,-0.1,0.1},32.6,35680};if(!sensors_online)*d=(qmi_diag_t){0};}
static bool recording,online;
bool track_recorder_manual_active(void){return recording;}
void track_recorder_set_manual(bool b){recording=b;}
static track_state_t track_demo;
track_status_t track_recorder_status(void){return recording?(track_status_t){TRACK_RECORDING,3,125,"track_001.gpx"}:(track_status_t){track_demo};}
uint32_t track_recorder_interval_seconds(uint8_t i){return ((int[]){5,10,30,60,120,300})[i%6];}
void gps_link_get_status(gps_link_status_t *s){*s=(gps_link_status_t){9600,true,true,44,43,72533,1228,1228,9950,50,true,'A',18,12,16,22.5431,114.0579};
 if(!sensors_online)*s=(gps_link_status_t){9600,true,false,44,43};}
size_t gps_link_get_recent_lines(char *s,size_t n,uint32_t l){if(!sensors_online)return 0;return snprintf(s,n,"$GNRMC,022530.00,A,2232.586,N,11403.474,E,38.9,068.0,221226,,,A\n$GNGGA,022530.00,2232.586,N,11403.474,E,1,18,0.8,36.0,M,0.0,M,,\n$GNVTG,068.0,T,,M,38.9,N,72.0,K,A");}
void elm_diag_read(elm_link_t *l,elm_history_t *h){
 if(!sensors_online){*l=(elm_link_t){0};if(h)*h=(elm_history_t){0};return;}
 *l=(elm_link_t){true,true,100,esp_timer_get_time()/1000,1,"OBDII","ELM327 v1.5","ISO 15765-4 CAN"};
 if(h)*h=(elm_history_t){5,5,{{"010C","41 0C 25 80"},{"010D","41 0D 48"},{"0105","41 05 80"},{"0142","41 42 35 E8"},{"ATRV","13.8V"}}};
}
static i18n_text_id_t radio_demo;
static remote_state_t remote_demo;
static bool saved_demo;
void capture_remote_detail(bool active);
void radio_read(bool b,radio_state_t *r){
 *r=(radio_state_t){.status=I18N_RAD_READY,.enabled=true,.count=3,
 .list={{"Instrument-Lab",-43,true},{"Studio-2G",-56,true},{"Guest",-68,false}}};
 if(online){r->status=I18N_RAD_ONLINE;r->connected=true;strcpy(r->peer,b?"OBDII":"Instrument-Lab");strcpy(r->ip,"192.168.1.86");strcpy(r->mac,"02:00:00:00:00:01");}
 if(b){r->obd_saved=saved_demo;r->obd_address[0]=0x16;r->obd_address[1]=0xa2;r->remote=remote_demo;strcpy(r->list[0].name,"OBDII");r->count=1;r->list[0].address[0]=0x16;r->list[0].address[1]=0xa2;}
 if(radio_demo){
    r->status=radio_demo;r->enabled=radio_demo!=I18N_RAD_OFF;
    r->scanning=b && radio_demo==I18N_RAD_SEARCH; r->busy=radio_demo==I18N_RAD_WAIT || radio_demo==I18N_RAD_SEARCH;
    r->count=0;strcpy(r->peer,b?"OBDII":"Instrument-Lab");
 }
}
bool radio_submit(bool b,radio_op_t o,const radio_device_t *d,const char *pw){return true;}
static int sd_demo;
bool sd_browser_init(void){return sd_demo!=3;}
static unsigned req;
uint32_t sd_browser_request(const char *p,uint32_t page){return req=1;}
bool sd_browser_take_result(sd_browser_result_t *r){
 if(!req || sd_demo==1)return false;
 *r=(sd_browser_result_t){1,0,0,{"FAT32",32000000000ULL,12000000000ULL,20000000000ULL},"/sdcard",4,false,{{"map",true},{"flight",true},{"tracks",true},{"track_001.gpx",false,18240}}};
 if(sd_demo==2)r->count=0;
 if(sd_demo==4)r->error=ESP_FAIL;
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
       if(c==3 && i==3){
          for(int k=0;k<check_count && config_visible_page_count()<CONFIG_MAX_VISIBLE_PAGES;k++){
             if(lv_obj_has_state(checks[k],LV_STATE_CHECKED))continue;
             lv_obj_set_state(checks[k],LV_STATE_CHECKED,true);
             lv_obj_send_event(checks[k],LV_EVENT_VALUE_CHANGED,NULL);
          }
          settle(100);shot("09_full");
       }
       if(c==4 && i==0){
          configlvgl_button_confirm_long();settle(100);shot("09_saved");
          zero_ok=false;configlvgl_button_confirm_long();settle(100);shot("09_failed");zero_ok=true;
       }
       if(c==4 && (i==2 || i==3)){
          sensors_online=false;
          if(i==2)gps_link_update(NULL);else obd_update(NULL);
          settle(150);shot("09_offline_%d",i);
          sensors_online=true;if(i==2)gps_link_update(NULL);else obd_update(NULL);
       }
       if(c==4 && i==1){sensors_online=false;settle(350);shot("09_gyro");sensors_online=true;}
       if(c==0 && (i==1 || i==2)){
          const i18n_text_id_t states[]={I18N_RAD_OFF,I18N_RAD_SEARCH,I18N_RAD_WAIT,I18N_RAD_EMPTY,I18N_RAD_ERROR,I18N_WIFI_AUTH_FAILED};
          for(int k=0;k<(i==1?6:5);k++){radio_demo=states[k];settle(250);shot("09_radio_%d_%d",i,k);}
          radio_demo=0;online=true;settle(300);shot("09_online_%d",i);online=false;settle(300);
          if(i==2 && getenv("S3_REMOTE_PREVIEW")){
              settle(250);shot("remote_idle");
              remote_demo=(remote_state_t){.status=I18N_REMOTE_PICK,.count=2,
                .found={{0xda,4},{0x78,0x86}},.rssi={-53,-72}};
              settle(250);shot("remote_scan");
              remote_demo=(remote_state_t){.status=I18N_REMOTE_PAIR_FAIL,.selected=true,
                .peer={0xda,4,0,0,0,2},.error=520};
              settle(250);shot("remote_error");
              online=true;remote_demo.count=1;remote_demo.found[0][0]=0x78;remote_demo.found[0][1]=0x86;remote_demo.ready=true;remote_demo.error=0;remote_demo.status=I18N_RAD_ONLINE;
              settle(250);shot("remote_ok");
              capture_remote_detail(true);settle(250);shot("remote_detail");online=false;capture_remote_detail(false);
              saved_demo=true;remote_demo.ready=false;remote_demo.paired=true;remote_demo.status=I18N_REMOTE_LOST;
              settle(250);shot("remote_saved");
              saved_demo=false;remote_demo=(remote_state_t){0};
          }
       }
       if(c==4 && i==3){obd_toggle(NULL);settle(100);shot("09_pause");}
       if(c==5 && i==1){
          for(int k=0;k<4;k++)sd_browser_ui_move(1);
          sd_browser_ui_confirm();settle(200);shot("09_file");sd_browser_ui_confirm();
          settle(100);
          for(sd_demo=1;sd_demo<=4;sd_demo++){
             lv_obj_send_event(sd_browser_screen,LV_EVENT_SCREEN_LOADED,NULL);
             settle(200);shot("09_sd_%d",sd_demo);
          }
          sd_demo=0;
       }
       if(c==5 && i==0){
          recording=true;settle(1300);shot("09_rec_%d",i+1);recording=false;
          for(int k=TRACK_WAIT_GPS;k<=TRACK_TASK_ERROR;k++){
             if(k==TRACK_RECORDING)continue;
             track_demo=k;track_screen_update(NULL);settle(100);shot("09_track_%d",k);
          }
          track_demo=TRACK_STOPPED;
          set_option_value(track_mode_list,CONFIG_SAVE_TRACK_MODE,TRACK_AUTO);
          settle(600);shot("09_auto");
       }
       if(c==0 && i==1){extern void password(void);password();settle(250);shot("09_password");}
       lv_screen_load(config_main_screen);show_menu_level(c);
    }
 }
}

void colors(void){
 for(int i=0;i<MENU_THEME_OPTIONS;i++){
    select_theme(i);show_menu_level(-1);scroll_menu_to(2,LV_ANIM_OFF);settle(300);shot("09_theme_%d",i);
 }
}
