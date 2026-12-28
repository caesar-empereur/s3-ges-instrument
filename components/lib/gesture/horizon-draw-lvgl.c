#include "horizon-draw-lvgl.h"

#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"

#define HORIZON_DEG_TO_RAD 0.01745329251994329577f

// Core 0 is already streaming QSPI and sampling the IMU. Avoid waiting
// on it when restoring only the damaged tiles of the next canvas.
#define HORIZON_PARALLEL_FILL_ENABLED 0
#define HORIZON_WORKER_CORE 0
// Let the panel worker start the next transfer before filling more rows.
#define HORIZON_WORKER_PRIORITY 3
#define HORIZON_WORKER_STACK 3072
/* 行数太少时拆分不划算（任务切换开销），直接单核画。 */
#define HORIZON_PARALLEL_MIN_ROWS 64

typedef struct {
    lv_layer_t * layer;
    float center_x;
    float center_y;
    float nx;
    float ny;
    float pitch_offset;
    int32_t radius;
    uint16_t sky;
    uint16_t ground;
    int32_t y_start;
    int32_t y_end;
} horizon_job_t;

static horizon_tiles_t *active_tiles;
static bool reset_tiles;
void horizon_begin(horizon_tiles_t *tiles, uint32_t groups)
{
    active_tiles=tiles;
    if(tiles) {
        reset_tiles=tiles->groups!=groups;
        tiles->groups=groups;
    }
}

static void fill_span_raw(lv_layer_t * layer, int32_t y, int32_t x1, int32_t x2,
                      uint16_t color)
{
    /* 每条水平扫描线一次写入连续 RGB565 像素，减少逐像素函数调用开销。 */
    x1 = LV_MAX(x1, layer->_clip_area.x1);
    x2 = LV_MIN(x2, layer->_clip_area.x2);
    if(x2 < x1 || y < layer->_clip_area.y1 || y > layer->_clip_area.y2) {
        return;
    }

    uint16_t * pixel = lv_draw_buf_goto_xy(layer->draw_buf, x1, y);
    int32_t count = x2 - x1 + 1;
    if(((uintptr_t)pixel & 0x3u) != 0 && count > 0) {
        *pixel++ = color;
        count--;
    }

    uint32_t packed = color | ((uint32_t)color << 16);
    uint32_t * pixel32 = (uint32_t *)pixel;
    while(count >= 16) {
        for(int k = 0; k < 8; k++) pixel32[k] = packed;
        pixel32 += 8;
        count -= 16;
    }
    while(count >= 2) {
        *pixel32++ = packed;
        count -= 2;
    }
    if(count > 0) {
        *(uint16_t *)pixel32 = color;
    }
}

static void fill_span(lv_layer_t *layer,int y,int left,int right,uint16_t color)
{
    if(!active_tiles) {
        fill_span_raw(layer,y,left,right,color);
        return;
    }
    left=LV_MAX(left,0);
    right=LV_MIN(right,479);
    if(left>right) return;
    uint32_t mask=active_tiles->redraw[y/12] & (~0u<<(left/16)) &
                  ((2u<<(right/16))-1);
    while(mask) {
        int start=__builtin_ctz(mask);
        int end=start+__builtin_ctz(~(mask>>start));
        fill_span_raw(layer,y,LV_MAX(left,start*16),LV_MIN(right,end*16-1),color);
        mask &= ~0u<<end;
    }
}

/* 填充背景圆中 [y_start, y_end] 这些行；只写这些行对应的像素，可与其他行并行执行。 */
static void horizon_fill_rows(const horizon_job_t * job)
{
    lv_layer_t * bgSprP = job->layer;
    const float center_x = job->center_x;
    const float center_y = job->center_y;
    const float nx = job->nx;
    const float ny = job->ny;
    const float pitch_offset = job->pitch_offset;
    const int32_t radius = job->radius;
    const uint16_t sky = job->sky;
    const uint16_t ground = job->ground;

    for(int32_t y = job->y_start; y <= job->y_end; y++) {
        float dy = y - center_y;
        float half_width_sq = radius * radius - dy * dy;
        if(half_width_sq < 0) {
            continue;
        }

        float half_width = sqrtf(half_width_sq);
        int32_t left = (int32_t)ceilf(center_x - half_width);
        int32_t right = (int32_t)floorf(center_x + half_width);
        float left_distance = nx * (left - center_x) + ny * dy - pitch_offset;
        float right_distance = nx * (right - center_x) + ny * dy - pitch_offset;

        if((left_distance >= 0) == (right_distance >= 0)) {
            fill_span(bgSprP, y, left, right, left_distance >= 0 ? ground : sky);
            continue;
        }

        float split = center_x + (pitch_offset - ny * dy) / nx;
        if(nx > 0) {
            int32_t ground_start = (int32_t)ceilf(split);
            fill_span(bgSprP, y, left, ground_start - 1, sky);
            fill_span(bgSprP, y, ground_start, right, ground);
        }
        else {
            int32_t ground_end = (int32_t)floorf(split);
            fill_span(bgSprP, y, left, ground_end, ground);
            fill_span(bgSprP, y, ground_end + 1, right, sky);
        }
    }
}

#if HORIZON_PARALLEL_FILL_ENABLED
static TaskHandle_t horizon_worker_task;
static SemaphoreHandle_t horizon_worker_done;
static horizon_job_t horizon_worker_job;
static bool horizon_worker_failed;

static void horizon_worker_fn(void * arg)
{
    (void)arg;
    for(;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        horizon_fill_rows(&horizon_worker_job);
        xSemaphoreGive(horizon_worker_done);
    }
}

static bool horizon_worker_start(void)
{
    if(horizon_worker_task != NULL) {
        return true;
    }
    if(horizon_worker_failed) {
        return false;
    }
    horizon_worker_done = xSemaphoreCreateBinary();
    if(horizon_worker_done == NULL ||
       xTaskCreatePinnedToCore(horizon_worker_fn, "horizon_fill", HORIZON_WORKER_STACK, NULL,
                               HORIZON_WORKER_PRIORITY, &horizon_worker_task,
                               HORIZON_WORKER_CORE) != pdPASS) {
        horizon_worker_task = NULL;
        horizon_worker_failed = true;
        ESP_LOGE("horizon", "Failed to create horizon fill worker, using single-core fill");
        return false;
    }
    return true;
}
#endif

void drawSkyGroudAngleByCircleLvgl(lv_layer_t * bgSprP, float pitch,
                                   float roll, int32_t radius,
                                   float center_x, float center_y)
{
    if(bgSprP == NULL || bgSprP->draw_buf == NULL || radius <= 0 ||
       bgSprP->color_format != LV_COLOR_FORMAT_RGB565) {
        return;
    }

    /*
     * 地平线使用法向量表达。roll 改变法向量方向，pitch_offset 沿法向量
     * 平移地平线，因此不需要先生成大图再旋转，画面也不会出现旋转发虚。
     */
    uint16_t sky = lv_color_to_u16(lv_color_hex(HORIZON_LVGL_SKY_COLOR));
    uint16_t ground = lv_color_to_u16(lv_color_hex(HORIZON_LVGL_GROUND_COLOR));
    float roll_rad = roll * HORIZON_DEG_TO_RAD;
    float nx = -sinf(roll_rad);
    float ny = cosf(roll_rad);
    float pitch_offset = LV_CLAMP(-radius, pitch * (radius / 60.0f), radius);

    int32_t top = LV_MAX((int32_t)ceilf(center_y - radius), bgSprP->_clip_area.y1);
    int32_t bottom = LV_MIN((int32_t)floorf(center_y + radius), bgSprP->_clip_area.y2);
    if(bottom < top) {
        return;
    }

    if(active_tiles) {
        // A linear horizon has its extrema at the corners of a tile.
        float extent=7.5f*fabsf(nx)+5.5f*fabsf(ny)+.01f;
        const lv_area_t clip=bgSprP->_clip_area;
        const bool window=(active_tiles->groups&HORIZON_WINDOW)!=0;
        for(int r=0;r<40;r++){
            uint32_t s=0,g=0;
            uint32_t fixed=0,inside=0;
            for(int c=0;c<30;c++){
                if(window) {
                    int x=c*16,y=r*12;
                    if(x+15<clip.x1 || x>clip.x2 || y+11<clip.y1 || y>clip.y2) {
                        fixed |= 1u<<c;
                        continue;
                    }
                    // The window shape never moves. Even boundary tiles can
                    // be reused if the visible sky/ground stayed the same.
                    float dx=fabsf(x+7.5f-center_x)+7.5f,dy=fabsf(y+5.5f-center_y)+5.5f;
                    if(x>=clip.x1 && x+15<=clip.x2 && y>=clip.y1 && y+11<=clip.y2 &&
                       dx*dx+dy*dy<=radius*radius) inside |= 1u<<c;
                }
                float dist=nx*(c*16+7.5f-center_x)+ny*(r*12+5.5f-center_y)-pitch_offset;
                if(dist < -extent) s |= 1u<<c;
                if(dist > extent) g |= 1u<<c;
            }
            horizon_tiles_t *t=active_tiles;
            t->redraw[r]=reset_tiles ? ~0u : ~((s&t->sky[r])|(g&t->ground[r])|(fixed&t->fixed[r]));
            if(window) {
                uint32_t mask=t->redraw[r] & ~inside & HORIZON_ALL;
                while(mask) {
                    int x=__builtin_ctz(mask);
                    int n=__builtin_ctz(~(mask>>x));
                    for(int y=r*12;y<r*12+12;y++)
                        memset(lv_draw_buf_goto_xy(bgSprP->draw_buf,x*16,y),0,n*16*sizeof(uint16_t));
                    mask &= ~0u<<(x+n);
                }
            }
            t->fixed[r]=fixed;
            t->sky[r]=s;
            t->ground[r]=g;
        }
    }
    horizon_job_t job = {
        .layer = bgSprP,
        .center_x = center_x,
        .center_y = center_y,
        .nx = nx,
        .ny = ny,
        .pitch_offset = pitch_offset,
        .radius = radius,
        .sky = sky,
        .ground = ground,
        .y_start = top,
        .y_end = bottom,
    };

#if HORIZON_PARALLEL_FILL_ENABLED
    if(bottom - top + 1 >= HORIZON_PARALLEL_MIN_ROWS && horizon_worker_start()) {
        /* 下半部分交给 core 0，上半部分本核自己画，最后等两边都完成。 */
        // CPU0 also stages QSPI blocks while CPU1 fills the new canvas.
        int32_t mid = top + (bottom - top) * 2 / 3;
        horizon_worker_job = job;
        horizon_worker_job.y_start = mid + 1;
        xTaskNotifyGive(horizon_worker_task);

        job.y_end = mid;
        horizon_fill_rows(&job);
        xSemaphoreTake(horizon_worker_done, portMAX_DELAY);
        return;
    }
#endif
    horizon_fill_rows(&job);

}
