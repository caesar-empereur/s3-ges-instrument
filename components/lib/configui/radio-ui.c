#include "ui-memory.h"
#include "radio-ui.h"
#include "configlvgl.h"
#include "wireless/radio.h"
#include "font/app-font.h"
#include <string.h>
#include <stdio.h>

#define T(id) i18n_get(I18N_##id)
static bool ble, editing, dirty;
enum { LIST, OBD_DETAIL, REMOTE_DETAIL };
static int detail_page;
static lv_obj_t *root, *entry, *hint, *eye;
static lv_timer_t *poll;
static UI_BSS radio_state_t view, latest;
static radio_device_t chosen;
static uint32_t submitted;
static bool pending;

static lv_obj_t *text(lv_obj_t *p,const char *str,int x,int y,int w,uint32_t color) {
    lv_obj_t *o=lv_label_create(p);
    lv_obj_set_style_text_font(o,&app_font_22,0);
    lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_obj_set_width(o,w);
    lv_label_set_long_mode(o,LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
    lv_label_set_text(o,str);
    lv_obj_set_pos(o,x,y);
    return o;
}
static lv_obj_t *button(lv_obj_t *p,const char *str,int x,int y,int w,int h,uint32_t bg,lv_event_cb_t cb,int id) {
    lv_obj_t *o=lv_button_create(p);
    lv_obj_set_pos(o,x,y);
    lv_obj_set_size(o,w,h);
    lv_obj_set_style_pad_all(o,0,0);
    lv_obj_set_style_shadow_width(o,0,0);
    lv_obj_set_style_radius(o,15,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(bg),0);
    lv_obj_add_event_cb(o,cb,LV_EVENT_CLICKED,(void *)(intptr_t)id);
    lv_obj_t *l=text(o,str,0,0,w-8,0xFFFFFF);
    lv_obj_center(l);
    return l;
}
static void back(lv_event_t *e){(void)e;configlvgl_button_return();}
static void send(radio_op_t op,const radio_device_t *d,const char *password){
    if(pending) return;
    pending=radio_submit(ble,op,d,password);
    submitted=lv_tick_get();
    if(!pending && hint) lv_label_set_text(hint,T(RAD_ERROR));
}
static void action(lv_event_t *e){
    send((radio_op_t)(intptr_t)lv_event_get_user_data(e),NULL,NULL);
}
static void choose(lv_event_t *e){
    if(pending || view.busy || view.connected) return;
    chosen=view.list[(intptr_t)lv_event_get_user_data(e)];
    if(chosen.unsupported) {lv_label_set_text(hint,T(RAD_UNSUPPORTED));return;}
    if(!ble && chosen.secure){editing=dirty=true;return;}
    send(RADIO_JOIN,&chosen,NULL);
}
static void reveal(lv_event_t *e){
    (void)e;
    bool masked=lv_textarea_get_password_mode(entry);
    lv_textarea_set_password_mode(entry,!masked);
    lv_label_set_text(eye,masked?T(RAD_HIDE):T(RAD_SHOW));
}
static void submit(lv_event_t *e){
    (void)e;
    if(!editing || !entry || pending) return;
    const char *password=lv_textarea_get_text(entry);
    if(strlen(password)<8 || strlen(password)>63){lv_label_set_text(hint,T(RAD_LEN));return;}
    send(RADIO_JOIN,&chosen,password);
    if(pending) radio_ui_back();
}
bool radio_ui_back(void){
    if(detail_page){detail_page=LIST;dirty=true;return true;}
    if(!editing) return false;
    if(entry) lv_textarea_set_text(entry,"");
    editing=false;
    dirty=true;
    return true;
}
static void editor(void){
    text(root,chosen.name,62,14,356,0xFFFFFF);
    hint=text(root,T(RAD_PASSWORD),12,48,456,0x72DFFB);
    entry=lv_textarea_create(root);
    lv_obj_set_pos(entry,16,87);
    lv_obj_set_size(entry,350,60);
    lv_textarea_set_one_line(entry,true);
    lv_textarea_set_max_length(entry,63);
    lv_textarea_set_password_mode(entry,true);
    lv_textarea_set_password_show_time(entry,0);
    lv_obj_set_style_text_font(entry,&lv_font_montserrat_22,0);
    lv_obj_add_state(entry,LV_STATE_FOCUSED);
    eye=button(root,T(RAD_SHOW),373,87,91,60,0x17465C,reveal,0);
    button(root,T(RAD_CANCEL),24,159,183,51,0x24374B,back,0);
    button(root,T(RAD_CONNECT),219,159,237,51,0x007795,submit,0);
    lv_obj_t *kb=lv_keyboard_create(root);
    lv_obj_set_size(kb,472,246);
    lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,-14);
    lv_obj_set_style_text_font(kb,&lv_font_montserrat_18,LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb,lv_color_hex(0x081421),0);
    lv_obj_set_style_pad_all(kb,4,0);
    // Complete the printable ASCII set (the default symbol page omits ^, ~, | and grave).
    static const char *const symbols[]={
        "1","2","3","4","5","6","7","8","9","0",LV_SYMBOL_BACKSPACE,"\n",
        "abc","+","&","/","*","=","%","!","?","#","<",">","\n",
        "\\","@","$","(",")","{","}","[","]",";","\"","'","\n",
        "^","~","|","`",LV_SYMBOL_LEFT," ",LV_SYMBOL_RIGHT,LV_SYMBOL_OK,""
    };
    static const lv_buttonmatrix_ctrl_t controls[]={
        1,1,1,1,1,1,1,1,1,1,2,
        LV_KEYBOARD_CTRL_BUTTON_FLAGS|2,1,1,1,1,1,1,1,1,1,1,1,
        1,1,1,1,1,1,1,1,1,1,1,1,
        1,1,1,1,1,3,1,LV_KEYBOARD_CTRL_BUTTON_FLAGS|2
    };
    lv_keyboard_set_map(kb,LV_KEYBOARD_MODE_SPECIAL,symbols,controls);
    lv_keyboard_set_textarea(kb,entry);
    lv_obj_add_event_cb(kb,submit,LV_EVENT_READY,NULL);
    lv_obj_add_event_cb(kb,back,LV_EVENT_CANCEL,NULL);
}
static void detail(lv_event_t *e){
    if(pending || view.scanning) return;
    detail_page=(int)(intptr_t)lv_event_get_user_data(e);
    dirty=true;
}
static void manage(lv_event_t *e){
    if(pending) return;
    radio_op_t op=(radio_op_t)(intptr_t)lv_event_get_user_data(e);
    send(op,NULL,NULL);
    if(pending){detail_page=LIST;dirty=true;}
}
static void pick(lv_event_t *e){
    if(pending || view.busy || view.scanning || view.remote.busy) return;
    int i=(int)(intptr_t)lv_event_get_user_data(e);
    if(i<0){
        if(view.remote.selected){lv_label_set_text(hint,T(BLE_REPLACE));return;}
        radio_device_t d={0};
        memcpy(d.address,view.remote.found[-1-i],7);
        send(REMOTE_JOIN,&d,NULL);
    }else if(view.list[i].unsupported) lv_label_set_text(hint,T(BLE_UNKNOWN));
    else if(view.connected) lv_label_set_text(hint,T(BLE_SWITCH));
    else send(RADIO_JOIN,&view.list[i],NULL);
}
static void device_row(lv_obj_t *parent,int y,const char *name,const char *status,
                       uint32_t color,lv_event_cb_t cb,int id){
    lv_obj_t *label=button(parent,name,0,y,354,54,0x102E42,cb,id);
    lv_obj_t *row=lv_obj_get_parent(label);
    lv_obj_t *right=text(row,status,0,0,162,color);
    lv_obj_set_style_text_align(right,LV_TEXT_ALIGN_RIGHT,0);
    lv_obj_align(right,LV_ALIGN_RIGHT_MID,-12,0);
    lv_point_t size;
    lv_text_get_size(&size,status,&app_font_22,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
    lv_obj_set_width(label,354-38-LV_MIN(162,size.x));
    lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_LEFT,0);
    lv_obj_align(label,LV_ALIGN_LEFT_MID,14,0);
}
static void remote_name(char *out,size_t n,const uint8_t *addr){
    snprintf(out,n,"MUZHTEN  %02X%02X",addr[1],addr[0]);
}
static void bluetooth_overview(void){
    const remote_state_t *r=&view.remote;
    char name[48],line[96];
    lv_obj_t *title=text(root,T(MENU_BLE),85,24,310,0xFFFFFF);
    lv_obj_set_style_text_font(title,&app_font_28,0);
    if((detail_page==REMOTE_DETAIL && !r->selected) ||
       (detail_page==OBD_DETAIL && !view.connected && !view.obd_saved)) detail_page=LIST;
    if(detail_page){
        bool remote=detail_page==REMOTE_DETAIL;
        if(remote) remote_name(name,sizeof name,r->peer);
        bool online=remote?r->ready:view.connected;
        text(root,remote?name:online?view.peer:"OBDII",50,104,380,0xFFFFFF);
        const uint8_t *addr=remote?r->peer:view.obd_address;
        if(remote || !online) snprintf(line,sizeof line,"%02X:%02X:%02X:%02X:%02X:%02X",
            addr[5],addr[4],addr[3],addr[2],addr[1],addr[0]);
        text(root,remote || !online?line:view.mac,45,146,390,0xA6DDF4);
        const char *msg=remote?i18n_get(r->status):online?T(RAD_ONLINE):T(BLE_SAVED);
        if(remote && r->error && r->status!=I18N_REMOTE_LOST){
            snprintf(line,sizeof line,"%s (%d)",msg,r->error);msg=line;
        }
        hint=text(root,msg,20,193,440,!online?0xFFBF84:0x42F5B6);
        if(!r->busy && !view.busy){
            button(root,!online?T(REMOTE_RETRY):T(RAD_DROP),98,248,284,54,0x036D88,
                   manage,remote?(r->ready?REMOTE_DISCONNECT:REMOTE_RETRY):(online?RADIO_DROP:RADIO_RETRY));
            if(remote || !online || !strcmp(view.peer,"OBDII"))
                button(root,T(BLE_FORGET),98,312,284,54,0x923853,manage,remote?REMOTE_DROP:RADIO_FORGET);
        }
        button(root,T(RAD_BACK),146,380,188,48,0x173145,back,0);
        return;
    }
    lv_obj_t *head=text(root,T(BLE_CONNECTED),90,70,310,0x71DFFF);
    lv_obj_set_style_text_align(head,LV_TEXT_ALIGN_LEFT,0);
    lv_obj_t *group=lv_obj_create(root);
    lv_obj_remove_style_all(group);
    lv_obj_set_pos(group,63,106);
    lv_obj_set_size(group,354,116);
    lv_obj_remove_flag(group,LV_OBJ_FLAG_SCROLLABLE);
    int y=0;
    if(view.connected){
        device_row(group,y,view.peer,T(RAD_ONLINE),0x42F5B6,detail,OBD_DETAIL);y+=62;
    }
    if(r->ready){
        remote_name(name,sizeof name,r->peer);
        device_row(group,y,name,T(RAD_ONLINE),0x42F5B6,detail,REMOTE_DETAIL);y+=62;
    }
    if(!y) text(group,T(BLE_NONE),0,13,354,0x99B4C3);
    y=y>62?228:170;
    head=text(root,T(BLE_NEARBY),66,y+9,234,0x71DFFF);
    lv_obj_set_style_text_align(head,LV_TEXT_ALIGN_LEFT,0);
    if(!view.scanning && !view.busy && !r->busy)
        button(root,T(RAD_SCAN),309,y,106,46,0x036D88,action,RADIO_SCAN);
    const char *msg="";
    if(view.obd_save_failed) msg=T(REMOTE_STORE);
    if(view.busy || view.status==I18N_RAD_ERROR) msg=i18n_get(view.status);
    if(view.scanning) msg=T(RAD_SEARCH);
    else if(r->busy || r->status==I18N_REMOTE_STORE || r->status==I18N_RAD_ERROR) msg=i18n_get(r->status);
    hint=text(root,msg,55,y+50,370,0xFFBF84);
    if(view.scanning || view.busy || r->busy) return;
    lv_obj_t *list=lv_obj_create(root);
    lv_obj_remove_style_all(list);
    lv_obj_set_pos(list,63,y+50);
    lv_obj_set_size(list,354,396-y-50);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);
    int pos=0;
    if(r->selected && !r->ready){
        remote_name(name,sizeof name,r->peer);
        const char *state=r->error && r->status!=I18N_REMOTE_LOST?i18n_get(r->status):
                          r->paired?T(BLE_PAIRED):T(REMOTE_RETRY);
        device_row(list,pos,name,state,0xFFBF84,detail,REMOTE_DETAIL);pos+=62;
    }
    if(view.obd_saved && !view.connected){
        snprintf(name,sizeof name,"OBDII  %02X%02X",view.obd_address[1],view.obd_address[0]);
        device_row(list,pos,name,T(BLE_SAVED),0x71DFFF,detail,OBD_DETAIL);pos+=62;
    }
    for(int i=0;i<r->count;i++){
        remote_name(name,sizeof name,r->found[i]);
        device_row(list,pos,name,T(RAD_CONNECT),0x71DFFF,pick,-1-i);pos+=62;
    }
    for(int pass=0;pass<2;pass++) for(int i=0;i<view.count;i++){
        const radio_device_t *d=&view.list[i];
        if(d->unsupported!=pass || (view.obd_saved && !view.connected && !memcmp(view.obd_address,d->address,7)) ||
           (view.connected && !memcmp(view.connected_address,d->address,7))) continue;
        snprintf(name,sizeof name,"%s  %02X%02X",d->name,d->address[1],d->address[0]);
        device_row(list,pos,name,d->unsupported?T(BLE_UNKNOWN):T(RAD_CONNECT),
                   d->unsupported?0x99B4C3:0x71DFFF,pick,i);pos+=62;
    }
    if(!pos && !*msg) lv_label_set_text(hint,view.status==I18N_RAD_EMPTY?T(RAD_EMPTY):T(BLE_SCAN_HINT));
    if(pos) lv_obj_set_pos(hint,65,402);
    lv_obj_set_width(hint,350);
    lv_obj_set_x(hint,65);
}
static void overview(void){
    if(ble && view.enabled){bluetooth_overview();return;}
    lv_obj_t *title=text(root,ble?T(MENU_BLE):T(MENU_WIFI),60,28,360,0xFFFFFF);
    lv_obj_set_style_text_font(title,&app_font_28,0);
    char message[112];
    const char *status=i18n_get(view.status);
    if(!ble && view.wifi_reason){
        snprintf(message,sizeof message,"%s (%u)",status,(unsigned)view.wifi_reason);
        status=message;
    }
    bool failed=!ble && !view.busy && !view.connected &&
                view.status!=I18N_RAD_OFF && view.status!=I18N_RAD_READY;
    hint=text(root,status,12,89,456,view.connected?0x42F5B6:failed?0xFFAD78:0x71DFFF);
    if(!view.enabled) {
        if(failed || view.status==I18N_RAD_ERROR)
            button(root,T(RAD_SCAN),112,208,256,65,0x036D88,action,RADIO_ENABLE);
        return;
    }
    char detail[84];
    if(view.connected) {
        lv_obj_set_style_text_font(hint,&app_font_28,0);
        lv_obj_t *peer=text(root,view.peer,16,162,448,0xFFFFFF);
        lv_obj_set_style_text_font(peer,&app_font_28,0);
        lv_label_set_long_mode(peer,LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_height(peer,92);
        lv_obj_t *address=text(root,ble?view.mac:view.ip,16,260,448,0xA6DDF4);
        lv_obj_set_style_text_font(address,&app_font_28,0);
        button(root,T(RAD_DROP),112,350,256,65,0x923853,action,RADIO_DROP);
        return;
    }
    text(root,(view.status==I18N_RAD_WAIT || view.status==I18N_WIFI_DHCP)?view.peer:"2.4 GHz",12,141,290,0xF0F6FF);
    if(!view.busy) button(root,T(RAD_SCAN),311,130,142,54,0x036D88,action,RADIO_SCAN);
    if(view.busy || !view.count) return;
    lv_obj_t *list=lv_obj_create(root);
    lv_obj_remove_style_all(list);
    lv_obj_set_pos(list,22,197);
    lv_obj_set_size(list,436,265);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);
    for(int i=0;i<view.count;i++){
        const radio_device_t *d=&view.list[i];
        lv_obj_t *label=button(list,d->name,4,i*74,428,66,0x102E42,choose,i);
        lv_obj_set_width(label,260);
        lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_LEFT,0);
        lv_obj_align(label,LV_ALIGN_LEFT_MID,14,0);
        snprintf(detail,sizeof detail,"%s %d dBm",d->secure?T(RAD_LOCK):T(RAD_OPEN),d->rssi);
        lv_obj_t *signal=text(lv_obj_get_parent(label),detail,0,0,156,0x83CEE5);
        lv_obj_align(signal,LV_ALIGN_RIGHT_MID,-4,0);
    }
}
static void refresh(lv_timer_t *timer){
    (void)timer;
    if(!root || (editing && !dirty)) return;
    if(pending && lv_tick_elaps(submitted)<180) return;
    pending=false;
    radio_read(ble,&latest);
    if(!dirty && ble && view.scanning && latest.scanning) return;
    if(!dirty && (!ble || !memcmp(&view.remote,&latest.remote,sizeof view.remote)) && view.status==latest.status && view.enabled==latest.enabled &&
       view.busy==latest.busy && view.connected==latest.connected &&
       (latest.busy || !memcmp(&view,&latest,sizeof view))) return;
    dirty=false;
    view=latest;
    entry=hint=eye=NULL;
    lv_obj_clean(root);
    if(editing) editor(); else overview();
    configlvgl_radio_content_ready(root);
}
static void screen_event(lv_event_t *e){
    lv_obj_t *screen=lv_event_get_target(e);
    if(lv_event_get_code(e)==LV_EVENT_SCREEN_LOADED){
        root=screen;
        ble=(bool)(intptr_t)lv_event_get_user_data(e);
        detail_page=LIST;editing=pending=false;
        dirty=true;
        refresh(NULL);
        if(!view.enabled){
            lv_label_set_text(hint,T(RAD_START));
            send(RADIO_ENABLE,NULL,NULL);
        }
        poll=lv_timer_create(refresh,100,NULL);
    }else if(lv_event_get_code(e)==LV_EVENT_SCREEN_UNLOADED && root==screen){
        lv_timer_delete(poll);
        radio_ui_back();
        lv_obj_clean(root);
        entry=hint=eye=root=NULL;
    }
}
lv_obj_t *radio_ui_create(bool is_ble){
    lv_obj_t *screen=lv_obj_create(NULL);
    lv_obj_remove_style_all(screen);
    lv_obj_remove_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen,lv_color_hex(0x06121F),0);
    lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);
    lv_obj_add_event_cb(screen,screen_event,LV_EVENT_ALL,(void *)(intptr_t)is_ble);
    return screen;
}
