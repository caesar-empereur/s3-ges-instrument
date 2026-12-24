#include "ui-memory.h"
#include "radio-ui.h"
#include "configlvgl.h"
#include "wireless/radio.h"
#include "font/app-font.h"
#include <string.h>
#include <stdio.h>

#define T(id) i18n_get(I18N_##id)
static bool ble, editing, dirty;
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
static void overview(void){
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
    if(ble && view.status==I18N_RAD_WAIT){
        text(root,view.peer,16,162,448,0xFFFFFF);
        button(root,T(RAD_DROP),112,350,256,65,0x923853,action,RADIO_DROP);
        return;
    }
    if(ble) text(root,"S3-Instrument",12,141,290,0xF0F6FF);
    else text(root,(view.status==I18N_RAD_WAIT || view.status==I18N_WIFI_DHCP)?view.peer:"2.4 GHz",12,141,290,0xF0F6FF);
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
        snprintf(detail,sizeof detail,"%s %d dBm",ble?"":(d->secure?T(RAD_LOCK):T(RAD_OPEN)),d->rssi);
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
    if(!dirty && view.status==latest.status && view.enabled==latest.enabled &&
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
        editing=pending=false;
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
