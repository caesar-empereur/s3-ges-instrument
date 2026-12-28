
#include "lvgl-display-init.h"
#include "touch_config.h"
#include "menu-slide.h"
#include "screen-rotation.h"
#include <Arduino.h>
#include <math.h>
#include <algorithm>
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <lvgl.h>
#include "misc/cache/instance/lv_image_cache.h"
#include "misc/cache/instance/lv_image_header_cache.h"

#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "bsp/touch.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "../gesture/gesture-lvgl.h"
#include "../gesture/horizon-draw-lvgl.h"
#include "fps-monitor.h"
#include "../refresh/refresh-data.h"
#include "../speed/speed-ui.h"
#include "../configui/configlvgl.h"
#include "../configui/config-save.h"
#include "../map/map-ui.h"
#include "../BATTERY/battery-ui.h"
#include "../audio/audio.h"
#include "../pins/pin-config.h"
static esp_lcd_touch_handle_t tp_handle;

#define MAX_TOUCH_POINTS 5

#define LVGL_TICK_PERIOD 5  // ms
#define MAP_IMAGE_CACHE_SIZE (512 * 1024)
#define MAP_IMAGE_HEADER_CACHE_COUNT 128
static lv_display_t *lv_display;
static lv_indev_t *indev_touchpad;
static uint16_t touch_x[MAX_TOUCH_POINTS] = { 0 };
static uint16_t touch_y[MAX_TOUCH_POINTS] = { 0 };
static uint16_t touch_strength[MAX_TOUCH_POINTS] = { 0 };
static uint8_t touch_cnt = 0;
static bool touch_pressed = false;
static const char * MAP_TOUCH_TAG = "map_touch";
static bool ignore_gfx_gesture_until_release = false;
static portMUX_TYPE flush_mux=portMUX_INITIALIZER_UNLOCKED;
static uint32_t flush_count;
static uint64_t flush_pixels;
static uint64_t flush_total_us;
static uint32_t flush_max_us;

extern "C" void lvgl_ignore_gfx_gesture_until_release(void) {
    ignore_gfx_gesture_until_release = true;
}

extern "C" void lvgl_get_and_reset_flush_stats(uint32_t * count, uint64_t * pixels,
                                                uint64_t * total_us, uint32_t * max_us) {
    portENTER_CRITICAL(&flush_mux);
    *count = flush_count;
    *pixels = flush_pixels;
    *total_us = flush_total_us;
    *max_us = flush_max_us;
    flush_count = 0;
    flush_pixels = 0;
    flush_total_us = 0;
    flush_max_us = 0;
    portEXIT_CRITICAL(&flush_mux);
}


#if 0 // Arduino_GFX display handles are no longer used.
#if defined(SCREEN_MIPI)
extern Arduino_DSI_Display *gfx; // Display handle
#elif defined(SCREEN_RGB)
extern Arduino_RGB_Display *gfx; // Display handle
#else 
extern Arduino_CO5300 *gfx;
#endif
#endif

extern "C" void lvgl_clear_and_refresh_screen(void) {
    if(lv_display == NULL) {
        return;
    }
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(lv_display);
}


static bool poll_touch(uint16_t *x,uint16_t *y,uint16_t *strength,uint8_t *count,uint8_t max_points)
{
    *count = 0;
    esp_lcd_touch_point_data_t points[MAX_TOUCH_POINTS];
    if(!tp_handle || esp_lcd_touch_read_data(tp_handle)!=ESP_OK ||
       esp_lcd_touch_get_data(tp_handle,points,count,max_points)!=ESP_OK) return false;
    for(int i=0;i<*count;i++){
        x[i]=points[i].x; y[i]=points[i].y;
        if(strength) strength[i]=points[i].strength;
    }
    return *count>0;
}
// Preserve the down and release edges even during a slow full-screen redraw.
// Only this task accesses the CST9217; all LVGL calls remain on the UI task.
struct TouchSample {
    uint16_t x[MAX_TOUCH_POINTS],y[MAX_TOUCH_POINTS];
    uint8_t count;
};
static QueueHandle_t touch_queue;
static void touch_worker(void*){
    TouchSample sample={};
    uint8_t previous=0;
    TickType_t next=xTaskGetTickCount();
    for(;;){
        poll_touch(sample.x,sample.y,nullptr,&sample.count,MAX_TOUCH_POINTS);
        if(sample.count || previous){
            if(xQueueSend(touch_queue,&sample,0)!=pdTRUE){
                TouchSample obsolete;
                xQueueReceive(touch_queue,&obsolete,0);
                xQueueSend(touch_queue,&sample,0);
            }
        }
        previous=sample.count;
        vTaskDelayUntil(&next,pdMS_TO_TICKS(10));
    }
}
static bool read_touch_points(uint16_t *x,uint16_t *y,uint16_t *strength,uint8_t *count,uint8_t max_points){
    if(!touch_queue) return poll_touch(x,y,strength,count,max_points);
    static TouchSample current={};
    uint8_t previous=current.count;
    TouchSample next;
    if(xQueueReceive(touch_queue,&next,0)==pdTRUE){
        current=next;
        // Keep the first contact for gesture origin. Collapse subsequent
        // intermediate motion events, stopping before the next edge.
        if(previous && previous==current.count){
            while(xQueuePeek(touch_queue,&next,0)==pdTRUE && next.count==current.count){
                xQueueReceive(touch_queue,&current,0);
            }
        }
    }
    *count=current.count<max_points?current.count:max_points;
    for(int i=0;i<*count;i++){
        x[i]=current.x[i]; y[i]=current.y[i];
        if(strength) strength[i]=1;
    }
    return *count>0;
}
static int display_idf_get_width(){return 480;}
static int display_idf_get_height(){return 480;}
static uint8_t screen_turns;
static int display_idf_get_rotation(){return 90*screen_turns;}
static void display_idf_rotate_touch(uint16_t x,uint16_t y,uint16_t *u,uint16_t *v){
    auto p=screen::to_ui(x<480?x:479,y<480?y:479,screen_turns);
    *u=p.x; *v=p.y;
}
// The original CO5300 initialization writes MADCTL=0xA0 (BSP 270).
static esp_err_t set_panel_orientation(uint8_t turns){
    constexpr bsp_display_rotation_t orientation[]={
        BSP_DISPLAY_ROTATE_270,BSP_DISPLAY_ROTATE_0,BSP_DISPLAY_ROTATE_90,BSP_DISPLAY_ROTATE_180
    };
    return bsp_display_rotation_set(orientation[turns]);
}
// The attitude canvas is already RGB565. Stream it on CPU0 while CPU1
// paints the next canvas. LVGL and the worker never own the panel together.
// Reserve internal DMA memory for concurrent Wi-Fi and BLE. Keep both DMA paths double-buffered.
static constexpr int rows=12;
static constexpr int menu_bytes=288*24*2;
static uint16_t *dma[2];
// Render the scrolling list in larger bands to avoid 20 object-tree walks
// per frame. Keep the physical DMA strip size and touch polling unchanged.
static int async_bytes=480*480*2;
static uint16_t *async_buffers;
static void *normal_buffers[2];
static bool async_mode;
static SemaphoreHandle_t idle;
static QueueHandle_t frames;
static bool direct;
static const uint16_t *last_direct_frame;
static struct {
    uint16_t *from, *to;
    PageSlide direction;
    bool captured;
    int64_t start;
    int count, revealed;
    bool horizontal;
    int64_t requested;
    uint32_t transferred;
    const char *source;
    menu_slide::Image old_page,new_page;
} slide;
// In menus, retain the actual pixels sent to the panel. The other PSRAM
// frame is available as two partial LVGL buffers until the next transition.
static uint16_t *menu_cache;
static bool list_snapshot_stale;
static uint16_t *other_frame(const uint16_t *current){
    return current==async_buffers ? async_buffers+480*480 : async_buffers;
}
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t sent;
static bool on_sent(esp_lcd_panel_io_handle_t,esp_lcd_panel_io_event_data_t*,void*)
{
    BaseType_t wake=pdFALSE;
    xSemaphoreGiveFromISR(sent,&wake);
    return wake==pdTRUE;
}
// esp_lcd posts on_sent from inside the SPI ISR, before the bus lock
// handoff is complete. A submitter on the other core can re-enter
// spi_device_acquire_bus during that handoff and sleep forever. Keep
// every bitmap submission on the core that initialized the SPI bus.
// CPU0 still stages the next strip while the previous DMA is running.
struct PanelStrip {
    int left, top, right, bottom;
    const uint16_t *pixels;
    bool final=false;
    int slide_distance_px=0;
    uint16_t *cache=nullptr;
    menu_slide::Image *scan=nullptr;
};
static QueueHandle_t strips;
static void panel_submit(void *) {
    PanelStrip strip;
    while(xQueueReceive(strips,&strip,portMAX_DELAY)==pdTRUE){
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel,strip.left,strip.top,
                                                  strip.right,strip.bottom,strip.pixels));
    }
}

// The previous canvas is reused by the renderer immediately, so track
// the last panel contents independently of the two PSRAM canvases.
static bool full_present=true;
static horizon_tiles_t presented;
static void stream_frame(const uint16_t *frame){
    static_assert(rows==12);
    const auto *tiles=gesture_tiles_for(frame);
    int64_t start=esp_timer_get_time();
    int n=0;
    for(int y=0;y<480;y+=rows){
        int left=0,right=480,r=y/rows;
        if(!full_present && tiles && tiles->groups==presented.groups){
            uint32_t same=(tiles->sky[r]&presented.sky[r])|
                          (tiles->ground[r]&presented.ground[r]);
            uint32_t dirty=~same & 0x3fffffff;
            if(!dirty) continue;
            left=16*__builtin_ctz(dirty);
            right=16*(32-__builtin_clz(dirty));
        }
        int width=right-left;
        uint16_t *dst=dma[n&1];
        uint32_t *out=(uint32_t*)dst;
        for(int line=0;line<rows;line++){
            const uint32_t *src=(const uint32_t*)(frame+(y+line)*480+left);
            #pragma GCC unroll 8
            for(int i=0;i<width/2;i++){
                uint32_t x=src[i];
                *out++=((x&0xff00ff00u)>>8)|((x&0x00ff00ffu)<<8);
            }
        }
        if(n) xSemaphoreTake(sent,portMAX_DELAY);
        // Only one outstanding strip. The consumer copies the descriptor,
        // and the DMA buffer stays owned until on_sent, even on the last row.
        if(strips){
            PanelStrip strip{left,y,right,y+rows,dst};
            xQueueSend(strips,&strip,portMAX_DELAY);
        }else{
            ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel,left,y,right,y+rows,dst));
        }
        n++;
    }
    if(n) xSemaphoreTake(sent,portMAX_DELAY);
    if(tiles) presented=*tiles;
    full_present=!tiles;
    if(n) fps_monitor_frame_presented(esp_timer_get_time()-start);
}
static void stream_lvgl(const PanelStrip &area){
    static int64_t start;
    const int64_t begin=esp_timer_get_time();
    if(!start) start=begin;
    const int width=area.right-area.left;
    const int lines=(menu_bytes/(2*width)) & ~1;
    const auto *src=reinterpret_cast<const uint32_t*>(area.pixels);
    int n=0;
    for(int y=area.top;y<area.bottom;y+=lines){
        int h=std::min(lines,area.bottom-y);
        auto *out=static_cast<uint32_t*>(normal_buffers[n&1]);
        // align_area ensures even widths, so every row is word aligned.
        #pragma GCC unroll 8
        for(int i=0;i<width*h/2;i++){
            uint32_t x=*src++;
            out[i]=((x&0xff00ff00u)>>8)|((x&0x00ff00ffu)<<8);
        }
        if(n++) xSemaphoreTake(sent,portMAX_DELAY);
        PanelStrip strip{area.left,y,area.right,y+h,reinterpret_cast<uint16_t*>(out)};
        xQueueSend(strips,&strip,portMAX_DELAY);
        if(area.cache) menu_slide::remember(area.cache,strip.pixels,area.left,y,width,h);
    }
    xSemaphoreTake(sent,portMAX_DELAY);
    // A subsequent LVGL wait can be seconds later when the view is idle.
    // Measure on DMA completion instead, alongside the actual frame count.
    const int64_t end=esp_timer_get_time();
    const uint32_t us=end-begin;
    portENTER_CRITICAL(&flush_mux);
    flush_count++;
    flush_pixels+=width*(area.bottom-area.top);
    flush_total_us+=us;
    if(us>flush_max_us) flush_max_us=us;
    portEXIT_CRITICAL(&flush_mux);
    if(area.final){
        fps_monitor_frame_presented(end-start);
        start=0;
    }
}

static void stream_slide(int distance);
static void panel_worker(void*){
    PanelStrip job;
    while(xQueueReceive(frames,&job,portMAX_DELAY)){
        if(job.scan) job.scan->scan(job.pixels);
        else if(job.slide_distance_px) stream_slide(job.slide_distance_px);
        else if(job.right) stream_lvgl(job);
        else stream_frame(job.pixels);
        xSemaphoreGive(idle);
    }
}
static void queue_panel(PanelStrip job){
    xSemaphoreTake(idle,portMAX_DELAY);
    xQueueSend(frames,&job,portMAX_DELAY);
}
static void drain_panel(){
    xSemaphoreTake(idle,portMAX_DELAY);
    xSemaphoreGive(idle);
}
extern "C" bool lvgl_set_screen_rotation(uint8_t turns){
    // Called from the settings UI after touch release or a physical key.
    // Finish any outstanding menu transfer before changing panel orientation.
    if(turns>3 || direct) return false;
    if(turns==screen_turns) return true;
    if(async_mode) drain_panel();
    if(set_panel_orientation(turns)!=ESP_OK) return false;
    if(!config_save_set(CONFIG_SAVE_ROTATION,turns)){
        ESP_ERROR_CHECK(set_panel_orientation(screen_turns));
        return false;
    }
    screen_turns=turns;
    if(indev_touchpad) lv_indev_wait_release(indev_touchpad);
    lv_obj_invalidate(lv_screen_active());
    ESP_LOGI("panel","rotation=%d degrees saved",display_idf_get_rotation());
    return true;
}
void lvgl_set_external_present(bool active){
    if(direct==active) return;
    if((direct || async_mode) && frames) drain_panel();
    if(active) full_present=true;
    direct=active;
    battery_ui_set_direct_present(active);
    // A hidden canvas does not stop LVGL's system layer (FPS, etc.) from
    // rendering. Keep timers and input running but suspend panel redraws.
    lv_display_enable_invalidation(lv_display,!active);
    auto *refresh=lv_display_get_refr_timer(lv_display);
    if(active) lv_timer_pause(refresh);
    else {
        lv_timer_resume(refresh);
        lv_obj_invalidate(lv_screen_active());
    }
}
bool lvgl_present_external_frame(const uint16_t* frame,uint32_t w,uint32_t h,uint32_t stride){
    if(!direct || !dma[0] || !dma[1] || !frame || w!=480 || h!=480 || stride!=960) return false;
    last_direct_frame=frame;
    if(slide.from){
        memcpy(slide.to,frame,480*960);
        slide.captured=true;
        return true;
    }
    if(!frames || !ges_has_two_buffers()){
        stream_frame(frame);
        return true;
    }
    queue_panel({0,0,0,0,frame});
    return true;
}
// CO5300 requires even origins and even transfer dimensions.
static void align_area(lv_event_t *event){
    auto *a=static_cast<lv_area_t*>(lv_event_get_param(event));
    if(async_mode && ges_show_type==0) configlvgl_limit_scroll_damage(a);
    a->x1 &= ~1; a->y1 &= ~1;
    a->x2 |= 1; a->y2 |= 1;
}
static bool last_block;
static int64_t frame_start,block_start;
static uint8_t *prepared_pixels;
static void wait_panel(lv_display_t *disp){
    // LVGL 9.4 partial double buffering waits after drawing the next strip.
    // Endian-convert that strip while the previous one is still on the bus.
    // The manual final wait and single-buffer fallback have no next strip.
    if(async_mode){
        drain_panel();
        return;
    }
    if(!last_block && lv_display_is_double_buffered(disp)){
        auto *next=lv_display_get_buf_active(disp);
        prepared_pixels=next->data;
        lv_draw_sw_rgb565_swap(prepared_pixels,next->header.w*next->header.h);
    }
    xSemaphoreTake(sent,portMAX_DELAY);
    int64_t now=esp_timer_get_time();
    uint32_t us=now-block_start;
    flush_count++; flush_total_us+=us;
    if(us>flush_max_us) flush_max_us=us;
    if(last_block){
        fps_monitor_frame_presented(now-frame_start);
        frame_start=0;
    }
}
static void my_disp_flush(lv_display_t *disp,const lv_area_t *a,uint8_t *pixels){
    if(direct){lv_display_flush_ready(disp);return;}
    if(slide.from){
        slide.captured=true;
        lv_display_flush_ready(disp);
        return;
    }
    auto *cache=ges_show_type==0?menu_cache:nullptr;
    if(async_mode){
        // LVGL alternates buffers. Wait only when it has finished drawing
        // the next one, never at the end of the current list frame.
        // A scrolling list changes on every frame. Recreate its outgoing
        // snapshot once at navigation instead of copying each DMA strip.
        if(cache && configlvgl_list_visible()){
            list_snapshot_stale=true;
            cache=nullptr;
        }
        queue_panel({a->x1,a->y1,a->x2+1,a->y2+1,reinterpret_cast<uint16_t*>(pixels),
                     lv_display_flush_is_last(disp),0,cache});
        return;
    }
    block_start=esp_timer_get_time();
    if(!frame_start) frame_start=block_start;
    last_block=lv_display_flush_is_last(disp);
    uint32_t n=lv_area_get_size(a);
    flush_pixels+=n;
    if(prepared_pixels!=pixels) lv_draw_sw_rgb565_swap(pixels,n);
    prepared_pixels=nullptr;
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel,a->x1,a->y1,a->x2+1,a->y2+1,pixels));
    if(cache) menu_slide::remember(cache,reinterpret_cast<uint16_t*>(pixels),a->x1,a->y1,
                                   a->x2-a->x1+1,a->y2-a->y1+1);
    // Complete the last transfer now, even if the next redraw is seconds away.
    if(last_block){
        wait_panel(disp);
        lv_display_flush_ready(disp);
    }
}
extern "C" void lvgl_menu_slide_begin(bool back){
    if(ges_show_type==0 && !direct && menu_cache)
        page_slide_begin(back?PageSlide::MenuBack:PageSlide::MenuForward);
}

void page_slide_begin(PageSlide direction){
    if(slide.from || !async_buffers || async_bytes!=480*960 || (direct && !last_direct_frame)) return;
    slide.requested=esp_timer_get_time();
    slide.horizontal=direction==PageSlide::MenuForward || direction==PageSlide::MenuBack;
    // Finish all updates to the outgoing image before switching buffers.
    drain_panel();
    lv_display_flush_ready(lv_display);
    prepared_pixels=nullptr;
    async_mode=false;
    slide.direction=direction;
    slide.from=slide.horizontal ? menu_cache : async_buffers;
    slide.to=other_frame(slide.from);
    menu_cache=nullptr;
    if(slide.horizontal){
        slide.source=configlvgl_page_title();
        if(list_snapshot_stale && configlvgl_list_visible()){
            lv_display_set_buffers(lv_display,slide.from,nullptr,async_bytes,LV_DISPLAY_RENDER_MODE_FULL);
            lvgl_clear_and_refresh_screen();
            slide.old_page.prepare(slide.from);
        }else{
            queue_panel({0,0,0,0,slide.from,false,0,nullptr,&slide.old_page});
        }
    }else if(direction==PageSlide::MenuUp){
        if(direct) memcpy(slide.from,last_direct_frame,480*960);
        else {
            lv_display_set_buffers(lv_display,slide.from,nullptr,async_bytes,LV_DISPLAY_RENDER_MODE_FULL);
            lvgl_clear_and_refresh_screen();
        }
    }
    list_snapshot_stale=false;
    slide.captured=false;
    lv_display_set_buffers(lv_display,slide.to,nullptr,async_bytes,LV_DISPLAY_RENDER_MODE_FULL);
}

void page_slide_commit(){
    if(!slide.from) return;
    if(!direct && !slide.captured) lvgl_clear_and_refresh_screen();
    lv_display_set_buffers(lv_display,normal_buffers[0],normal_buffers[1],
                           menu_bytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
    if(!slide.captured){
        if(slide.horizontal) drain_panel();
        slide={};
        if(!direct) lv_obj_invalidate(lv_screen_active());
        return;
    }
    full_present=true;
    if(slide.horizontal){
        slide.new_page.prepare(slide.to);
        drain_panel();
    }else{
        lv_draw_sw_rgb565_swap(slide.to,480*480);
        if(slide.direction==PageSlide::MenuUp) lv_draw_sw_rgb565_swap(slide.from,480*480);
    }
    slide.start=esp_timer_get_time();
}

static void stream_menu_change(int distance){
    static_assert(rows==menu_slide::rows);
    const bool back=slide.direction==PageSlide::MenuBack;
    const menu_slide::View view{slide.from,slide.to,slide.old_page,slide.new_page,
        menu_slide::pose(slide.revealed,back),menu_slide::pose(distance,back)};
    int n=0;
    for(int b=0;b<menu_slide::bands;b++){
        uint32_t mask=view.damage(b);
        while(mask){
            int x;
            int w=menu_slide::next_run(mask,x);
            auto *out=dma[n&1];
            view.copy(out,b*rows,x,w);
            if(n++) xSemaphoreTake(sent,portMAX_DELAY);
            PanelStrip strip{x,b*rows,x+w,(b+1)*rows,out};
            xQueueSend(strips,&strip,portMAX_DELAY);
            slide.transferred+=w*rows;
        }
    }
    if(n) xSemaphoreTake(sent,portMAX_DELAY);
    slide.revealed=distance;
}

static void stream_slide(int distance){
    if(slide.horizontal){
        stream_menu_change(distance);
        return;
    }
    if(slide.direction!=PageSlide::MenuUp){
        int n=0;
        while(slide.revealed<distance){
            RevealBand band(slide.direction,slide.revealed,distance,rows);
            auto *out=dma[n&1];
            band.copy(out,slide.to);
            if(n++) xSemaphoreTake(sent,portMAX_DELAY);
            PanelStrip strip{band.x,0,band.x+band.width,480,out};
            xQueueSend(strips,&strip,portMAX_DELAY);
            slide.revealed+=band.width;
        }
        if(n) xSemaphoreTake(sent,portMAX_DELAY);
        return;
    }
    // Menu covers a stationary image. Rows above the leading edge never change.
    const int first=(480-distance)/rows*rows;
    for(int y=first;y<480;y+=rows){
        auto *out=dma[(y/rows)&1];
        for(int i=0;i<rows;i++)
            menu_row(out+i*480,slide.from,slide.to,distance,y+i);
        if(y!=first) xSemaphoreTake(sent,portMAX_DELAY);
        PanelStrip strip{0,y,480,y+rows,out};
        xQueueSend(strips,&strip,portMAX_DELAY);
    }
    xSemaphoreTake(sent,portMAX_DELAY);
}

void display_power_animation(bool show, uint16_t degrees){
    static bool resume_direct;
    static bool active;
    if(show && !active){
        resume_direct = direct;
        if(direct) lvgl_set_external_present(false);
        active = true;
    }
    battery_ui_power_frame(show, degrees);
    if(!show && active){
        active = false;
        if(resume_direct){
            lvgl_set_external_present(true);
            if(last_direct_frame) lvgl_present_external_frame(last_direct_frame,480,480,960);
        } else {
            lv_obj_invalidate(lv_screen_active());
            lv_refr_now(NULL);
        }
    }
}

bool page_slide_tick(){
    if(!slide.start) return false;
    const int64_t now=esp_timer_get_time();
    const bool menu=slide.direction==PageSlide::MenuUp || slide.horizontal;
    const int elapsed=(now-slide.start)/1000;
    // Use fixed small steps for configuration pages. Never skip several
    // positions when SPI or a radio task takes longer than one refresh.
    if(slide.horizontal && now-slide.start < slide.count*16667){
        vTaskDelay(1);
        return true;
    }
    const int distance=slide.horizontal ? slide.count+1 :
                       menu ? slide_distance(elapsed+16,450) : reveal_next(elapsed,slide.revealed);
    if(distance<=slide.revealed){
        vTaskDelay(1);
        return true;
    }
    queue_panel({0,0,0,0,nullptr,false,distance});
    drain_panel();
    // A pair of columns is not a frame. Keep FPS accounting at the original
    // sampling cadence while pacing the edge independently.
    if(menu || elapsed>=slide.count*16 || distance==480){
        fps_monitor_frame_presented(esp_timer_get_time()-now);
        ++slide.count;
    }
    if(distance==(slide.horizontal?menu_slide::frame_count:480)){
        if(slide.horizontal){
            int total=(esp_timer_get_time()-slide.start)/1000;
            ESP_LOGI("menu_slide","%s -> %s back=%d prep=%dms frames=%d draw=%dms pixel_load=%u%%",
                slide.source,configlvgl_page_title(),
                slide.direction==PageSlide::MenuBack,int((slide.start-slide.requested)/1000),
                slide.count,total,unsigned(100*slide.transferred/(480*480*slide.count)));
        }else{
            ESP_LOGI("slide","direction=%d samples=%d columns=%d duration=%dms",int(slide.direction),
                     slide.count,slide.revealed,int((esp_timer_get_time()-slide.start)/1000));
        }
        if(menu) menu_cache=slide.to;
        slide={};
    }
    if(!menu || slide.horizontal) return true;
    // Pace short menu transfers at about 60 Hz.
    int wait_ms=16-int((esp_timer_get_time()-now)/1000);
    if(wait_ms>0) vTaskDelay(pdMS_TO_TICKS(wait_ms));
    return true;
}

void my_touchpad_read(lv_indev_t *indev, lv_indev_data_t *data) {
#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_WAVESHARE_S3
    // The attitude/map page polls the same controller in lvgl_check_touch().
    // Do not consume a second CST9217 report for a menu hidden behind that page.
    if(ges_show_type != 0) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
#endif
    touch_pressed = read_touch_points(
      touch_x, touch_y, touch_strength, &touch_cnt, MAX_TOUCH_POINTS);

    data->continue_reading=touch_queue && uxQueueMessagesWaiting(touch_queue)>0;
    if (touch_pressed && touch_cnt > 0) {
        // Convert physical touch coordinates to the current logical screen.
        uint16_t rotated_x;
        uint16_t rotated_y;
        display_idf_rotate_touch(touch_x[0], touch_y[0], &rotated_x, &rotated_y);
        data->point.x = rotated_x;
        data->point.y = rotated_y;

        // Raw coordinates before rotation.
        // data->point.x = touch_x[0];
        // data->point.y = touch_y[0];
        data->state = LV_INDEV_STATE_PRESSED;
        // last_pressed = true;
        // 每次按下都拼接 String 并输出串口会拖慢刷新，需要调试时再打开。
        // Serial.println("x: " + String(data->point.x) + ", y: " +String(data->point.y));
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}




static void rotate_gesture_delta_to_ui(int32_t physical_dx, int32_t physical_dy,
                                       int32_t * ui_dx, int32_t * ui_dy)
{
    auto delta=screen::to_ui(physical_dx,physical_dy,screen_turns,0);
    *ui_dx=delta.x; *ui_dy=delta.y;
}
static uint16_t gesture_start_ui_y(uint16_t physical_x, uint16_t physical_y)
{
    uint16_t ui_x;
    uint16_t ui_y;
    display_idf_rotate_touch(physical_x, physical_y, &ui_x, &ui_y);
    return ui_y;
}

static bool handle_instrument_swipe(int x,int y,int dx,int dy){
    if(instrument_drawer_open()) return instrument_drawer_swipe(y,dx,dy);
    if(speed_theme_touch(ges_show_type,x,y,dx,dy)) return true;
    return instrument_drawer_swipe(y,dx,dy);
}

static bool point_in_gfx_switch_area(uint16_t x, uint16_t y)
{
#if REFRESH_LAYOUT_STRIP
    return x >= STRIP_CENTER_UI_X && x < STRIP_CENTER_UI_X + UI_W &&
           y >= STRIP_CENTER_UI_Y && y < STRIP_CENTER_UI_Y + UI_H;
#elif REFRESH_LAYOUT_RECTANGLE
    int32_t ix = x;
    int32_t iy = y;
    return ix >= RECT_LEFT_UI_X && ix < RECT_LEFT_UI_X + UI_W &&
           iy >= RECT_LEFT_UI_Y && iy < RECT_LEFT_UI_Y + UI_H;
#else
    (void)x;
    (void)y;
    return true;
#endif
}

#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
static void switch_gfx_screen_by_ui_swipe(int32_t ui_dx, int32_t ui_dy,
                                          uint16_t start_ui_x, uint16_t start_ui_y)
{
    int32_t distance_sq = ui_dx * ui_dx + ui_dy * ui_dy;
    bool distance_ready =
        distance_sq >= (GESTURE_DISTANCE_PIXEL * GESTURE_DISTANCE_PIXEL);
    if(handle_instrument_swipe(start_ui_x,start_ui_y,ui_dx,ui_dy)){
        audio_beep_play();
        return;
    }
    bool starts_in_switch_area = point_in_gfx_switch_area(start_ui_x, start_ui_y);
    bool starts_from_ui_bottom = start_ui_y >= display_idf_get_height() * 2 / 3;
    bool ui_swipe_up = ui_dy < 0 && -ui_dy > abs(ui_dx);
    bool ui_swipe_left = ui_dx < 0 && -ui_dx > abs(ui_dy);
    bool ui_swipe_right = ui_dx > 0 && ui_dx > abs(ui_dy);

    printf("Detected UI gesture: dx:%4d, dy:%4d, start_x:%u, start_y:%u, rotation:%u\n",
                  int(ui_dx), int(ui_dy), start_ui_x, start_ui_y, display_idf_get_rotation());

    if(distance_ready && starts_in_switch_area && starts_from_ui_bottom && ui_swipe_up) {
        audio_beep_play();
        return_to_lvgl();
        puts("return_to_lvgl");
    }
    else if(distance_ready && starts_in_switch_area && ui_swipe_left) {
        ges_show_type = gfx_next_screen_type(ges_show_type);
        audio_beep_play();
        update_gfx_screen();
        puts("touch from right to left");
    }
    else if(distance_ready && starts_in_switch_area && ui_swipe_right) {
        ges_show_type = gfx_prev_screen_type(ges_show_type);
        audio_beep_play();
        update_gfx_screen();
        puts("touch from left to right");
    }
}
#endif

static void switch_gfx_screen_horizontal(bool next)
{
    int old_type = ges_show_type;
    if(next) {
        ges_show_type = gfx_next_screen_type(ges_show_type);
    }
    else {
        ges_show_type = gfx_prev_screen_type(ges_show_type);
    }
    ESP_LOGI(MAP_TOUCH_TAG, "switch screen %d -> %d next=%d",
             old_type, ges_show_type, next ? 1 : 0);
    if(old_type != ges_show_type) {
        audio_beep_play();
    }
    update_gfx_screen();
}

static float point_distance(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    float dx = (float)x1 - (float)x0;
    float dy = (float)y1 - (float)y0;
    return sqrtf(dx * dx + dy * dy);
}

static bool point_in_rect(uint16_t x, uint16_t y, int32_t cx, int32_t cy, int32_t w, int32_t h)
{
    return x >= cx - w / 2 && x <= cx + w / 2 &&
           y >= cy - h / 2 && y <= cy + h / 2;
}

static bool point_in_map_panel(uint16_t x, uint16_t y)
{
#if REFRESH_LAYOUT_RECTANGLE
    bool in_x = x >= RECT_RIGHT_UI_X && x < RECT_RIGHT_UI_X + UI_W;
#if RECT_RIGHT_UI_Y > 0
    bool in_y = y < RECT_RIGHT_UI_Y + UI_H;
    in_y = y >= RECT_RIGHT_UI_Y && in_y;
#else
    bool in_y = y < UI_H;
#endif
    return in_x && in_y;
#elif REFRESH_LAYOUT_STRIP
    return ges_show_type == 7 &&
           x >= STRIP_CENTER_UI_X && x < STRIP_CENTER_UI_X + UI_W_MID &&
           y >= STRIP_CENTER_UI_Y && y < STRIP_CENTER_UI_Y + UI_H_MID;
#else
    (void)x;
    (void)y;
    return ges_show_type == 7;
#endif
}

static int s_map_control_last = 0;
static uint32_t s_map_control_last_ms = 0;
static uint32_t s_map_control_next_action_ms = 0;
static bool s_map_control_action_fired = false;

static int map_control_at(uint16_t x, uint16_t y)
{
#if REFRESH_LAYOUT_RECTANGLE
    int32_t h = UI_H;
    int32_t w = UI_W;
    int32_t panel_x = RECT_RIGHT_UI_X;
    int32_t panel_y = RECT_RIGHT_UI_Y;
#elif REFRESH_LAYOUT_STRIP
    int32_t h = UI_H_MID;
    int32_t w = UI_W_MID;
    int32_t panel_x = STRIP_CENTER_UI_X;
    int32_t panel_y = STRIP_CENTER_UI_Y;
#else
    int32_t h = display_idf_get_height();
    int32_t w = display_idf_get_width();
    int32_t panel_x = 0;
    int32_t panel_y = 0;
#endif
    int32_t zoom_cx = panel_x + w - 70;
    int32_t zoom_cy = panel_y + h / 2;
    int32_t zoom_btn = 94;

    if(point_in_rect(x, y, zoom_cx, zoom_cy - 110, zoom_btn, zoom_btn)) return 5;
    if(point_in_rect(x, y, zoom_cx, zoom_cy, zoom_btn, zoom_btn)) return 6;
    if(point_in_rect(x, y, zoom_cx, zoom_cy + 110, zoom_btn, zoom_btn)) return 7;
#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
    int32_t page_nav_y = panel_y + h - 30;
    if(point_in_rect(x, y, panel_x + 70, page_nav_y, 64, 64)) return 8;
    if(point_in_rect(x, y, panel_x + w - 70, page_nav_y, 64, 64)) return 9;
#endif
    return 0;
}

static void perform_map_control_action(int control)
{
#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
    if(control != 8 && control != 9) {
        audio_beep_play();
    }
#else
    audio_beep_play();
#endif
    switch(control) {
        case 5:
            map_ui_zoom_in();
            break;
        case 6:
            map_ui_zoom_out();
            break;
        case 7:
            map_ui_center_on_gps();
            break;
#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
        case 8:
            // Left button behaves like a right swipe: show the previous page.
            switch_gfx_screen_horizontal(false);
            break;
        case 9:
            // Right button behaves like a left swipe: show the next page.
            switch_gfx_screen_horizontal(true);
            break;
#endif
        default:
            break;
    }

    ESP_LOGI(MAP_TOUCH_TAG, "control=%d", control);
}

static void reset_map_control_state(void)
{
    s_map_control_last = 0;
    s_map_control_last_ms = 0;
    s_map_control_next_action_ms = 0;
    s_map_control_action_fired = false;
    map_ui_set_control_active(0);
}

static bool handle_map_control_touch(uint16_t x, uint16_t y)
{
    int control = map_control_at(x, y);
    if(control == 0) {
        reset_map_control_state();
        return false;
    }

    map_ui_set_control_active((uint8_t)control);

    uint32_t now = millis();
    static const uint32_t FEEDBACK_DELAY_MS = 70;
    static const uint32_t REPEAT_INTERVAL_MS = 180;

    if(control != s_map_control_last) {
        s_map_control_last = control;
        s_map_control_last_ms = now;
        s_map_control_next_action_ms = now + FEEDBACK_DELAY_MS;
        s_map_control_action_fired = false;
        return true;
    }

#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
    // Page navigation is deliberately fired once on release.  Switching while
    // the finger is still down would pass the same touch into the next page.
    if(control == 8 || control == 9) {
        return true;
    }
#endif

    if((int32_t)(now - s_map_control_next_action_ms) < 0) {
        return true;
    }

    if(control == 7 && s_map_control_action_fired) {
        return true;
    }

    perform_map_control_action(control);
    s_map_control_action_fired = true;
    s_map_control_last = control;
    s_map_control_last_ms = now;
    s_map_control_next_action_ms = now + REPEAT_INTERVAL_MS;
    return true;
}

static void release_map_control_touch(void)
{
    if(s_map_control_last >= 5 && !s_map_control_action_fired) {
        perform_map_control_action(s_map_control_last);
    }
    s_map_control_last = 0;
    s_map_control_last_ms = 0;
    s_map_control_next_action_ms = 0;
    s_map_control_action_fired = false;
    map_ui_set_control_active(0);
    map_ui_finish_interaction();
}

static void log_map_touch_stats(uint8_t point_count, bool pan_event, bool zoom_event)
{
    static uint32_t last_log_ms = 0;
    static uint32_t samples = 0;
    static uint32_t one_point_samples = 0;
    static uint32_t two_point_samples = 0;
    static uint32_t pan_events = 0;
    static uint32_t zoom_events = 0;

    uint32_t now = millis();
    if(last_log_ms == 0) {
        last_log_ms = now;
    }

    samples++;
    if(point_count == 1) {
        one_point_samples++;
    }
    else if(point_count >= 2) {
        two_point_samples++;
    }
    if(pan_event) {
        pan_events++;
    }
    if(zoom_event) {
        zoom_events++;
    }

    if(now - last_log_ms >= 1000) {
        ESP_LOGI(MAP_TOUCH_TAG,
                 "samples=%lu one=%lu two=%lu pan=%lu zoom=%lu last_points=%u",
                 (unsigned long)samples,
                 (unsigned long)one_point_samples,
                 (unsigned long)two_point_samples,
                 (unsigned long)pan_events,
                 (unsigned long)zoom_events,
                 (unsigned)point_count);
        samples = 0;
        one_point_samples = 0;
        two_point_samples = 0;
        pan_events = 0;
        zoom_events = 0;
        last_log_ms = now;
    }
}

static bool handle_map_touch_sample(bool pressed, const uint16_t * raw_x,
                                    const uint16_t * raw_y, uint8_t point_count)
{
    static bool active = false;
    static bool edge_candidate = false;
    static bool control_active = false;
    static bool map_drag_active = false;
    static bool map_drag_block_logged = false;
    static uint16_t start_x = 0;
    static uint16_t start_y = 0;
    static uint16_t last_x = 0;
    static uint16_t last_y = 0;
    static uint16_t raw_start_x = 0;
    static uint16_t raw_start_y = 0;
    static uint16_t raw_last_x = 0;
    static uint16_t raw_last_y = 0;
    static uint32_t press_start_ms = 0;
    static uint32_t last_drag_log_ms = 0;
    static uint32_t last_pressed_seen_ms = 0;
    static uint32_t drag_move_count = 0;

    if(!pressed || point_count == 0) {
        if(!active) {
            log_map_touch_stats(0, false, false);
            return false;
        }

        uint32_t now = millis();
        static const uint32_t MAP_TOUCH_RELEASE_GRACE_MS = 120;
        if(active && last_pressed_seen_ms != 0 &&
           now - last_pressed_seen_ms < MAP_TOUCH_RELEASE_GRACE_MS) {
            log_map_touch_stats(0, false, false);
            return true;
        }

        log_map_touch_stats(0, false, false);
        if(active) {
            int32_t dx = (int32_t)last_x - (int32_t)start_x;
            int32_t dy = (int32_t)last_y - (int32_t)start_y;
            ESP_LOGI(MAP_TOUCH_TAG,
                     "touch up mode=%s held=%lums dx=%ld dy=%ld edge=%d control=%d moves=%lu",
                     control_active ? "control" : (map_drag_active ? "drag" : "gesture"),
                     (unsigned long)(now - press_start_ms),
                     (long)dx,
                     (long)dy,
                     edge_candidate ? 1 : 0,
                     control_active ? 1 : 0,
                     (unsigned long)drag_move_count);
        }
        if(control_active) {
            release_map_control_touch();
        }
        else if(map_drag_active) {
            map_ui_finish_interaction();
        }
        else if(active) {
            int32_t visual_dx = (int32_t)last_x - (int32_t)start_x;
            int32_t visual_dy = (int32_t)last_y - (int32_t)start_y;
            int32_t physical_dx = (int32_t)raw_last_x - (int32_t)raw_start_x;
            int32_t physical_dy = (int32_t)raw_last_y - (int32_t)raw_start_y;
            int32_t ui_dx;
            int32_t ui_dy;
            rotate_gesture_delta_to_ui(physical_dx, physical_dy, &ui_dx, &ui_dy);
            int32_t distance_sq = ui_dx * ui_dx + ui_dy * ui_dy;
            bool distance_ready =
                distance_sq >= (GESTURE_DISTANCE_PIXEL * GESTURE_DISTANCE_PIXEL);
            bool horizontal = abs(ui_dx) > abs(ui_dy);
            bool starts_from_bottom = start_y >= display_idf_get_height() * 2 / 3;

            ESP_LOGI(MAP_TOUCH_TAG,
                     "map edge gesture visual_dx=%ld visual_dy=%ld ui_dx=%ld ui_dy=%ld edge=%d",
                     (long)visual_dx,
                     (long)visual_dy,
                     (long)ui_dx,
                     (long)ui_dy,
                     edge_candidate ? 1 : 0);

            if(instrument_drawer_swipe(start_y,ui_dx,ui_dy)){
                audio_beep_play();
            }
            else if(!REFRESH_LAYOUT_RECTANGLE &&
               distance_ready && starts_from_bottom && ui_dy < 0 && -ui_dy > abs(ui_dx)) {
                audio_beep_play();
                return_to_lvgl();
            }
            else if(!REFRESH_LAYOUT_RECTANGLE &&
                    edge_candidate && distance_ready && horizontal) {
                switch_gfx_screen_horizontal(ui_dx < 0);
            }
            else {
                release_map_control_touch();
            }
        }
        else if(active) {
            release_map_control_touch();
        }

        active = false;
        edge_candidate = false;
        control_active = false;
        map_drag_active = false;
        map_drag_block_logged = false;
        last_drag_log_ms = 0;
        last_pressed_seen_ms = 0;
        drag_move_count = 0;
        return true;
    }

    last_pressed_seen_ms = millis();

    uint16_t ui_x[MAX_TOUCH_POINTS] = {0};
    uint16_t ui_y[MAX_TOUCH_POINTS] = {0};
    for(uint8_t i = 0; i < point_count; i++) {
        display_idf_rotate_touch(raw_x[i], raw_y[i], &ui_x[i], &ui_y[i]);
    }

    if(!active && !point_in_map_panel(ui_x[0], ui_y[0])) {
        reset_map_control_state();
        return false;
    }

    if(point_count == 1 && (!active || control_active) &&
       handle_map_control_touch(ui_x[0], ui_y[0])) {
        active = true;
        edge_candidate = false;
        control_active = true;
        map_drag_active = false;
        start_x = ui_x[0];
        start_y = ui_y[0];
        last_x = ui_x[0];
        last_y = ui_y[0];
        raw_start_x = raw_x[0];
        raw_start_y = raw_y[0];
        raw_last_x = raw_x[0];
        raw_last_y = raw_y[0];
        press_start_ms = millis();
        ESP_LOGI(MAP_TOUCH_TAG, "touch down control x=%u y=%u", ui_x[0], ui_y[0]);
        log_map_touch_stats(point_count, true, false);
        return true;
    }

    if(point_count >= 2) {
        control_active = false;
        map_drag_active = false;
        active = true;
        edge_candidate = false;
        log_map_touch_stats(point_count, false, false);
        return true;
    }

    if(!active) {
        active = true;
        control_active = false;
        map_drag_active = false;
        start_x = ui_x[0];
        start_y = ui_y[0];
        last_x = ui_x[0];
        last_y = ui_y[0];
        raw_start_x = raw_x[0];
        raw_start_y = raw_y[0];
        raw_last_x = raw_x[0];
        raw_last_y = raw_y[0];
        press_start_ms = millis();
        map_drag_block_logged = false;
        last_drag_log_ms = 0;
        drag_move_count = 0;
        edge_candidate =
            start_x <= display_idf_get_width() / 8 ||
            start_x >= display_idf_get_width() - display_idf_get_width() / 8;
        ESP_LOGI(MAP_TOUCH_TAG, "touch down map x=%u y=%u edge=%d",
                 start_x, start_y, edge_candidate ? 1 : 0);
        log_map_touch_stats(point_count, false, false);
        return true;
    }

    uint32_t now = millis();
    int32_t dx = (int32_t)ui_x[0] - (int32_t)last_x;
    int32_t dy = (int32_t)ui_y[0] - (int32_t)last_y;
    int32_t total_dx = (int32_t)ui_x[0] - (int32_t)start_x;
    int32_t total_dy = (int32_t)ui_y[0] - (int32_t)start_y;
    int32_t total_distance_sq = total_dx * total_dx + total_dy * total_dy;
    static const uint32_t MAP_DRAG_HOLD_MS = 180;
    bool hold_ready = now - press_start_ms >= MAP_DRAG_HOLD_MS;
    bool still_drag_candidate =
        total_distance_sq <= (GESTURE_DISTANCE_PIXEL * GESTURE_DISTANCE_PIXEL);

    if(!map_drag_active && start_y>54 && hold_ready && still_drag_candidate) {
        map_drag_active = true;
        edge_candidate = false;
        last_x = ui_x[0];
        last_y = ui_y[0];
        last_drag_log_ms = now;
        drag_move_count = 0;
        ESP_LOGI(MAP_TOUCH_TAG,
                 "drag start held=%lums x=%u y=%u total_dx=%ld total_dy=%ld",
                 (unsigned long)(now - press_start_ms),
                 ui_x[0],
                 ui_y[0],
                 (long)total_dx,
                 (long)total_dy);
        log_map_touch_stats(point_count, false, false);
        return true;
    }

    if(!map_drag_active && hold_ready && !still_drag_candidate && !map_drag_block_logged) {
        map_drag_block_logged = true;
        ESP_LOGI(MAP_TOUCH_TAG,
                 "drag blocked held=%lums total_dx=%ld total_dy=%ld dist2=%ld limit2=%ld",
                 (unsigned long)(now - press_start_ms),
                 (long)total_dx,
                 (long)total_dy,
                 (long)total_distance_sq,
                 (long)(GESTURE_DISTANCE_PIXEL * GESTURE_DISTANCE_PIXEL));
    }

    if(map_drag_active) {
        if(abs(dx) >= 2 || abs(dy) >= 2) {
            // Keep a one-pixel noise floor, but accumulate slow movements
            // from the last accepted coordinate instead of discarding them.
            map_ui_pan_by_pixels(dx,dy);
            last_x=ui_x[0];
            last_y=ui_y[0];
            map_ui_finish_interaction();
            drag_move_count++;
            if(last_drag_log_ms == 0 || now - last_drag_log_ms >= 500) {
                last_drag_log_ms = now;
                ESP_LOGI(MAP_TOUCH_TAG,
                         "drag move count=%lu dx=%ld dy=%ld total_dx=%ld total_dy=%ld",
                         (unsigned long)drag_move_count,
                         (long)dx,
                         (long)dy,
                         (long)total_dx,
                         (long)total_dy);
            }
        }
        log_map_touch_stats(point_count, true, false);
        return true;
    }

    last_x = ui_x[0];
    last_y = ui_y[0];
    raw_last_x = raw_x[0];
    raw_last_y = raw_y[0];
    log_map_touch_stats(point_count, false, false);
    return true;
}

bool lvgl_touch_init(bool skip){
    bsp_display_cfg_t cfg={};
    cfg.touch_flags.swap_xy=true;
    cfg.touch_flags.mirror_y=true;
    ESP_ERROR_CHECK(bsp_i2c_init());
    // This is the only time we own the bus exclusively. Never reset it
    // underneath the IMU, PMIC or audio worker after startup.
    if(!skip){
        for(int attempt=1;attempt<=2;++attempt){
            delay(80);
            esp_err_t err=bsp_touch_new(&cfg,&tp_handle);
            if(err==ESP_OK && tp_handle) return true;
            tp_handle=nullptr;
            esp_err_t reset=i2c_master_bus_reset(bsp_i2c_get_handle());
            ESP_LOGW("touch","init attempt=%d err=%s bus reset=%s",
                     attempt,esp_err_to_name(err),esp_err_to_name(reset));
        }
    }
    ESP_LOGE("touch","CST9217 unavailable, using buttons");
    return false;
}
void lvgl_display_init(){
    lv_init();
    lv_image_cache_resize(MAP_IMAGE_CACHE_SIZE, true);
    lv_image_header_cache_resize(MAP_IMAGE_HEADER_CACHE_COUNT, true);
    ESP_LOGI("lvgl_display",
             "LV image cache configured: compile=%u runtime=%u header=%u",
             (unsigned)LV_CACHE_DEF_SIZE,
             (unsigned)MAP_IMAGE_CACHE_SIZE,
             (unsigned)MAP_IMAGE_HEADER_CACHE_COUNT);

    lv_display = lv_display_create(display_idf_get_width(), display_idf_get_height());
    lv_display_set_flush_cb(lv_display, my_disp_flush);
    constexpr int bytes=480*rows*2;
    bsp_display_config_t cfg={};
    cfg.max_transfer_sz=menu_bytes;
    esp_lcd_panel_io_handle_t io;
    const BaseType_t spi_core=xPortGetCoreID();
    ESP_ERROR_CHECK(bsp_display_new(&cfg,&panel,&io));
    screen_turns=config_save_get(CONFIG_SAVE_ROTATION);
    ESP_ERROR_CHECK(set_panel_orientation(screen_turns));
    ESP_LOGI("panel","rotation=%d degrees",display_idf_get_rotation());
    sent=xSemaphoreCreateBinary();
    assert(sent);
    esp_lcd_panel_io_callbacks_t cb={};
    cb.on_color_trans_done=on_sent;
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io,&cb,nullptr));
    // Separate storage is essential even when my_disp_flush discards the
    // result: LVGL writes into its draw buffers before calling the flush hook.
    // At 288 pixels wide this fits 24 rows per DMA block.
    constexpr auto caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
    auto *buffer=heap_caps_malloc(menu_bytes,caps);
    auto *second=heap_caps_malloc(menu_bytes,caps);
    assert(buffer);
    // The BSP leaves the panel off. Reuse the first draw buffer before LVGL
    // owns it, and wait for every strip (including the last) to reach GRAM.
    static_assert(bytes <= menu_bytes && 480 % rows == 0);
    memset(buffer, 0, bytes);
    for(int y=0; y<480; y+=rows){
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel,0,y,480,y+rows,buffer));
        if(xSemaphoreTake(sent,pdMS_TO_TICKS(1000))!=pdTRUE)
            ESP_ERROR_CHECK(ESP_ERR_TIMEOUT);
    }
    ESP_LOGI("panel","480x480 black frame complete, enabling display");
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel,true));
    vTaskDelay(pdMS_TO_TICKS(600)); // Original CO5300 display-on settling time.
    const int brightness=config_save_get(CONFIG_SAVE_BRIGHTNESS);
    ESP_ERROR_CHECK(bsp_display_brightness_set(brightness));
    ESP_LOGI("panel","brightness=%d%%",brightness);
    lv_display_set_flush_wait_cb(lv_display,wait_panel);
    lv_display_add_event_cb(lv_display,align_area,LV_EVENT_INVALIDATE_AREA,nullptr);
    lv_display_set_buffers(lv_display,buffer,second,menu_bytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
    dma[0]=(uint16_t*)heap_caps_malloc(bytes,caps);
    dma[1]=(uint16_t*)heap_caps_malloc(bytes,caps);
    if(!dma[0] || !dma[1]){
        heap_caps_free(dma[0]); heap_caps_free(dma[1]);
        dma[0]=dma[1]=nullptr;
    }
    ESP_LOGI("panel","LVGL=%d direct=%d free internal=%u",second?2:1,dma[0]?2:0,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    // If a worker cannot be allocated, use synchronous presentation
    // on the UI/SPI core. Never fall back to cross-core SPI submissions.
    idle=xSemaphoreCreateBinary();
    if(idle && dma[0]){
        xSemaphoreGive(idle);
        strips=xQueueCreate(1,sizeof(PanelStrip));
        frames=xQueueCreate(1,sizeof(PanelStrip));
        TaskHandle_t submitter=nullptr;
        if(!strips || !frames ||
           xTaskCreatePinnedToCore(panel_submit,"lcd_tx",3584,nullptr,5,&submitter,spi_core)!=pdPASS ||
           xTaskCreatePinnedToCore(panel_worker,"panel",4096,nullptr,4,nullptr,1-spi_core)!=pdPASS){
            if(submitter) vTaskDelete(submitter);
            if(strips) vQueueDelete(strips);
            if(frames) vQueueDelete(frames);
            strips=frames=nullptr;
        }
    }
    ESP_LOGI("panel","SPI submit core=%d, staging=%s",int(spi_core),frames?"parallel":"sync");
    normal_buffers[0]=buffer;
    normal_buffers[1]=second;
    if(frames && second){
        async_buffers=static_cast<uint16_t*>(heap_caps_aligned_alloc(64,2*async_bytes,
                                               MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        if(!async_buffers){
            async_bytes=288*480*2;
            async_buffers=static_cast<uint16_t*>(heap_caps_aligned_alloc(64,2*async_bytes,
                                                 MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        }
    }
    ESP_LOGI("panel","async LVGL buffer bytes=%d",async_buffers?async_bytes:menu_bytes);
    if(tp_handle) touch_queue=xQueueCreate(16,sizeof(TouchSample));
    if(touch_queue && xTaskCreatePinnedToCore(touch_worker,"touch",4096,nullptr,3,nullptr,0)!=pdPASS){
        vQueueDelete(touch_queue);
        touch_queue=nullptr;
    }
    fps_monitor_init();

    indev_touchpad = lv_indev_create();
    lv_indev_set_type(indev_touchpad, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev_touchpad, my_touchpad_read);
    lv_timer_set_period(lv_indev_get_read_timer(indev_touchpad),10);
    // lv_indev_set_read_cb(indev_touchpad, double_touch_read);


    lv_tick_set_cb([]() -> uint32_t { return esp_timer_get_time()/1000; });

    /*
     * 默认刷新定时器 16ms 与主循环周期对不上，帧间隔会在 16/33ms 之间跳动。
     * 改短后只要有脏区就立即渲染，实际帧率由 flush 中的 VSYNC 等待限制在屏幕刷新率。
     */
    lv_timer_set_period(lv_display_get_refr_timer(lv_display), 5);

    lv_display_set_dpi(lv_display, 150);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);

}

/*
 * GFX 页面主循环让出 CPU。原来每圈固定 delay(5)，会直接叠加到帧间隔上。
 * 现在只保证每圈至少间隔 GFX_LOOP_MIN_PERIOD_MS：
 * - 有画面刷新时，flush 已经阻塞等待过 VSYNC，一圈远超 5ms，只再让出 1 tick；
 * - 画面没变化时，避免主循环空转把传感器/触摸 I2C 读得过于频繁。
 */
#define GFX_LOOP_MIN_PERIOD_MS 5
static inline void gfx_loop_yield(void)
{
    static TickType_t last_loop_tick = 0;
    const bool ring=ges_show_type==6 || ges_show_type==9;
    const TickType_t min_period = pdMS_TO_TICKS(ring?2:GFX_LOOP_MIN_PERIOD_MS);
    TickType_t elapsed = xTaskGetTickCount() - last_loop_tick;
    vTaskDelay(elapsed < min_period ? min_period - elapsed : 1);
    last_loop_tick = xTaskGetTickCount();
}

// Change buffer ownership only between timer passes, after the worker
// has released the last buffer. Keep other pages on
// their original buffers, including the allocation-failure path.
static void update_async_buffers(){
    if(!async_buffers || slide.from) return;
    bool active=!direct && (ges_show_type==7 ||
                             (ges_show_type==0 && configlvgl_list_visible()));
    bool leaving=ges_show_type!=0 && menu_cache;
    if(active==async_mode && !leaving) return;
    drain_panel();
    lv_display_flush_ready(lv_display);
    prepared_pixels=nullptr;
    async_mode=active;
    if(leaving) menu_cache=nullptr;
    if(active){
        auto *buffer=menu_cache?other_frame(menu_cache):async_buffers;
        int bytes=menu_cache?async_bytes/2:async_bytes;
        lv_display_set_buffers(lv_display,buffer,buffer+bytes/2,bytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
    }
    else lv_display_set_buffers(lv_display,normal_buffers[0],normal_buffers[1],
                                menu_bytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
}

void lvgl_check_touch(){
    update_async_buffers();
    // When a GFX page is active, poll touch for gestures and map controls.
    if(ges_show_type != 0 ){
        //Serial.println("ges_show_type != 0");

        static uint16_t first_touch_x = 0xffffu;
        static uint16_t first_touch_y = 0xffffu;
        static uint16_t last_touch_x = 0xffffu;
        static uint16_t last_touch_y = 0xffffu;
        static bool lastPressed = false;
#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
        static uint32_t last_touch_seen_ms = 0;
#endif
        uint16_t raw_x[MAX_TOUCH_POINTS] = {0};
        uint16_t raw_y[MAX_TOUCH_POINTS] = {0};
        uint16_t touch_x = 0;
        uint16_t touch_y = 0;
        uint8_t touch_cnt = 0;

        bool pressed = read_touch_points(
            raw_x, raw_y, NULL, &touch_cnt, MAX_TOUCH_POINTS);
        if(touch_cnt > 0) {
            touch_x = raw_x[0];
            touch_y = raw_y[0];
        }

#if REFRESH_LAYOUT_RECTANGLE
        if(!ignore_gfx_gesture_until_release &&
           handle_map_touch_sample(pressed, raw_x, raw_y, touch_cnt)) {
            ges_show_handler();
            gfx_loop_yield();
            return;
        }
#else
        if(ges_show_type == 7 && !instrument_drawer_open() && !ignore_gfx_gesture_until_release) {
            handle_map_touch_sample(pressed, raw_x, raw_y, touch_cnt);
            ges_show_handler();
            gfx_loop_yield();
            return;
        }
#endif

        if(ignore_gfx_gesture_until_release){
            if(!pressed){
                ignore_gfx_gesture_until_release = false;
                lastPressed = false;
                first_touch_x = 0xffffu;
                first_touch_y = 0xffffu;
                last_touch_x = 0xffffu;
                last_touch_y = 0xffffu;
#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
                last_touch_seen_ms = 0;
#endif
            }
            ges_show_handler();
            gfx_loop_yield();
            return;
        }
    

#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
        uint32_t now = millis();
        static const uint32_t TOUCH_RELEASE_GRACE_MS = 50;
        if(pressed == true) {
            uint16_t ui_x;
            uint16_t ui_y;
            display_idf_rotate_touch(touch_x, touch_y, &ui_x, &ui_y);

            if(lastPressed == false && !point_in_gfx_switch_area(ui_x, ui_y)) {
                update_gfx_screen();
            }
            else {
                if(lastPressed == false) {
                    first_touch_x = touch_x;
                    first_touch_y = touch_y;
                    lastPressed = true;
                }
                last_touch_x = touch_x;
                last_touch_y = touch_y;
                last_touch_seen_ms = now;
            }
        }
        else if(lastPressed == false) {
            update_gfx_screen();
        }
        else if(now - last_touch_seen_ms < TOUCH_RELEASE_GRACE_MS) {
            pressed = true;
        }

        if(pressed == false && lastPressed == true) {
            int32_t physical_dx = (int32_t)last_touch_x - (int32_t)first_touch_x;
            int32_t physical_dy = (int32_t)last_touch_y - (int32_t)first_touch_y;
            int32_t ui_dx;
            int32_t ui_dy;
            rotate_gesture_delta_to_ui(physical_dx, physical_dy, &ui_dx, &ui_dy);
            uint16_t start_ui_x;
            uint16_t start_ui_y;
            display_idf_rotate_touch(first_touch_x, first_touch_y, &start_ui_x, &start_ui_y);
            switch_gfx_screen_by_ui_swipe(ui_dx, ui_dy, start_ui_x, start_ui_y);
            lastPressed = false;
            first_touch_x = 0xffffu;
            first_touch_y = 0xffffu;
            last_touch_x = 0xffffu;
            last_touch_y = 0xffffu;
            last_touch_seen_ms = 0;
        }

        ges_show_handler();
        gfx_loop_yield();
        return;
    }

#else
        //Serial.printf("pressed= %d\n" , pressed);
        static uint32_t last_contact = 0;
        if(pressed==true){
            if(lastPressed==false){
                first_touch_x = touch_x;
                first_touch_y = touch_y;
                lastPressed = true;
            }
            last_touch_x = touch_x;
            last_touch_y = touch_y;

            last_contact = millis();
        }
        else if(millis()-last_contact >= TOUCH_SLIDE_COOLDOWN_TIME){
            update_gfx_screen();
        }
        else {
            pressed = true;
        }
        //Serial.println("pressed= %d, lastPressed= %d\n" , pressed, lastPressed);
        if(pressed==false && lastPressed==true){
            int32_t physical_dx = (int32_t)last_touch_x - (int32_t)first_touch_x;
            int32_t physical_dy = (int32_t)last_touch_y - (int32_t)first_touch_y;
            int32_t ui_dx;
            int32_t ui_dy;
            rotate_gesture_delta_to_ui(physical_dx, physical_dy, &ui_dx, &ui_dy);

            int32_t distance_sq = ui_dx * ui_dx + ui_dy * ui_dy;
            bool distance_ready =
                distance_sq >= (GESTURE_DISTANCE_PIXEL * GESTURE_DISTANCE_PIXEL);
            uint16_t start_ui_x;
            uint16_t start_ui_y;
            display_idf_rotate_touch(first_touch_x, first_touch_y, &start_ui_x, &start_ui_y);
            bool starts_in_switch_area = point_in_gfx_switch_area(start_ui_x, start_ui_y);
            bool starts_from_ui_bottom = start_ui_y >= display_idf_get_height() * 2 / 3;
            bool ui_swipe_up = ui_dy < 0 && -ui_dy > abs(ui_dx);
            bool ui_swipe_left = ui_dx < 0 && -ui_dx > abs(ui_dy);
            bool ui_swipe_right = ui_dx > 0 && ui_dx > abs(ui_dy);
            printf("Detected UI gesture: dx:%4d, dy:%4d, start_x:%u, start_y:%u, rotation:%u\n",
                          int(ui_dx), int(ui_dy), start_ui_x, start_ui_y, display_idf_get_rotation());

            if(handle_instrument_swipe(start_ui_x,start_ui_y,ui_dx,ui_dy)){
                audio_beep_play();
                lastPressed=false;
                ges_show_handler();
                gfx_loop_yield();
                return;
            }
            // Swipe up from the bottom returns to the LVGL config screen.

            if(distance_ready && starts_in_switch_area && starts_from_ui_bottom && ui_swipe_up) {
                audio_beep_play();
                return_to_lvgl();
                puts("return_to_lvgl");
                
            }
            if(distance_ready && starts_in_switch_area && ui_swipe_left) {
                ges_show_type = gfx_next_screen_type(ges_show_type);
                audio_beep_play();
                update_gfx_screen();
                puts("touch from right to left");
            }
            if(distance_ready && starts_in_switch_area && ui_swipe_right) {
                ges_show_type = gfx_prev_screen_type(ges_show_type);
                audio_beep_play();
                update_gfx_screen();
                puts("touch from left to right");
            }
            lastPressed = false;
        }
    }
#endif
    ges_show_handler();
    gfx_loop_yield();
}

