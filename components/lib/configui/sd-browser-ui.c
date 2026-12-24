#include "ui-memory.h"
#include "sd-browser-ui.h"
#include "config-lvgl-ui.h"
#include "../map/sd-browser.h"
#include "../i18n/i18n.h"
#include "../font/app-font.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

enum {
    SD_CONTROL_PARENT = 0,
    SD_CONTROL_PREVIOUS,
    SD_CONTROL_NEXT,
    SD_CONTROL_REFRESH,
    SD_CONTROL_COUNT,
};

static lv_obj_t * root, * content, * info_label, * total_value_label;
static lv_obj_t * used_label, * used_value_label, * path_label, * empty_label;
static lv_obj_t * controls[SD_CONTROL_COUNT + SD_BROWSER_PAGE_SIZE];
static lv_obj_t * names[SD_BROWSER_PAGE_SIZE], * sizes[SD_BROWSER_PAGE_SIZE];
static lv_obj_t * modal;
static lv_timer_t * poll_timer;
static UI_BSS sd_browser_result_t shown;
static char current_path[SD_BROWSER_PATH_MAX];
static uint32_t current_page, pending_id;
static bool loading;
static int selected;

#define SD_CONTENT_X 85
#define SD_CONTENT_W (CONFIG_SCREEN_W - 110)
#define SD_INFO_Y 52
#define SD_PATH_Y 94
#define SD_FILE_LIST_Y 132
#define SD_FILE_LIST_BOTTOM 410
#define SD_CONTROL_Y (CONFIG_SCREEN_H - 50)
#define SD_CONTROL_W 88
#define SD_CONTROL_H 36
#define SD_CONTROL_GAP 6

static void bytes_text(uint64_t bytes, char * out, size_t size)
{
    if(bytes >= 1024ULL * 1024 * 1024) snprintf(out, size, "%.2f GiB", (double)bytes / (1024.0 * 1024 * 1024));
    else if(bytes >= 1024ULL * 1024) snprintf(out, size, "%.1f MiB", (double)bytes / (1024.0 * 1024));
    else if(bytes >= 1024) snprintf(out, size, "%.1f KiB", (double)bytes / 1024);
    else snprintf(out, size, "%llu B", (unsigned long long)bytes);
}

static lv_obj_t * text(lv_obj_t * parent, const char * value, int x, int y, int w, int h)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_font(label, &app_font_22, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, value);
    return label;
}

static void focus(void)
{
    int count = SD_CONTROL_COUNT + (int)shown.count;
    if(selected >= count) selected = 0;
    for(int i = 0; i < SD_CONTROL_COUNT + SD_BROWSER_PAGE_SIZE; ++i) {
        lv_obj_set_style_outline_width(controls[i], i == selected ? 2 : 0, 0);
        lv_obj_set_style_outline_color(controls[i], lv_color_white(), 0);
        lv_obj_set_style_outline_pad(controls[i], 2, 0);
    }
}

static void control_enabled(lv_obj_t * object, bool enabled)
{
    if(enabled) lv_obj_remove_state(object, LV_STATE_DISABLED);
    else lv_obj_add_state(object, LV_STATE_DISABLED);
}

static void request_page(void)
{
    shown.count = 0;
    shown.has_more = false;
    for(int i = 0; i < SD_BROWSER_PAGE_SIZE; ++i) lv_obj_add_flag(controls[SD_CONTROL_COUNT + i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(path_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(total_value_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(used_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(used_value_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(info_label, SD_CONTENT_W, 78);
    lv_label_set_text_fmt(path_label, "%s  [%lu]", current_path + strlen(MAP_SD_MOUNT_POINT),
                          (unsigned long)current_page + 1);
    if(!strcmp(current_path, MAP_SD_MOUNT_POINT)) lv_label_set_text_fmt(path_label, "/  [%lu]", (unsigned long)current_page + 1);
    lv_label_set_text(info_label, i18n_get(I18N_SD_LOADING));
    pending_id = sd_browser_init() ? sd_browser_request(current_path, current_page) : 0;
    loading = pending_id != 0;
    if(!loading) lv_label_set_text(info_label, i18n_get(I18N_SD_TASK_ERROR));
    control_enabled(controls[SD_CONTROL_PARENT], strcmp(current_path, MAP_SD_MOUNT_POINT) != 0);
    control_enabled(controls[SD_CONTROL_PREVIOUS], false);
    control_enabled(controls[SD_CONTROL_NEXT], false);
    focus();
}

static void poll(lv_timer_t * timer)
{
    (void)timer;
    static UI_BSS sd_browser_result_t incoming;
    if(!sd_browser_take_result(&incoming) || incoming.request_id != pending_id) return;
    shown = incoming;
    loading = false;
    if(shown.error != ESP_OK) {
        lv_label_set_text_fmt(info_label, i18n_get(I18N_SD_READ_ERROR_FMT), esp_err_to_name(shown.error));
        lv_obj_add_flag(path_label, LV_OBJ_FLAG_HIDDEN);
        control_enabled(controls[SD_CONTROL_PREVIOUS], current_page > 0);
        return;
    }
    char total[32], used[32];
    bytes_text(shown.info.total_bytes, total, sizeof(total));
    bytes_text(shown.info.used_bytes, used, sizeof(used));
    lv_obj_set_size(info_label, 68, 30);
    lv_label_set_text(info_label, i18n_get(I18N_SD_TOTAL));
    lv_label_set_text(total_value_label, total);
    lv_label_set_text(used_label, i18n_get(I18N_SD_USED));
    lv_label_set_text(used_value_label, used);
    lv_obj_remove_flag(total_value_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(used_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(used_value_label, LV_OBJ_FLAG_HIDDEN);
    for(unsigned i = 0; i < shown.count; ++i) {
        const sd_browser_entry_t * entry = &shown.entries[i];
        lv_label_set_text(names[i], entry->name);
        if(entry->directory) {
            lv_obj_set_style_text_font(sizes[i], &app_font_22, 0);
            lv_label_set_text(sizes[i], i18n_get(I18N_SD_DIRECTORY));
        }
        else {
            lv_obj_set_style_text_font(sizes[i], &lv_font_montserrat_14, 0);
            char size[32];
            bytes_text(entry->size_bytes, size, sizeof(size));
            lv_label_set_text(sizes[i], size);
        }
        lv_obj_remove_flag(controls[SD_CONTROL_COUNT + i], LV_OBJ_FLAG_HIDDEN);
    }
    if(shown.count == 0) lv_obj_remove_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    control_enabled(controls[SD_CONTROL_PREVIOUS], current_page > 0);
    control_enabled(controls[SD_CONTROL_NEXT], shown.has_more);
    focus();
}

static void close_modal(lv_event_t * event)
{
    (void)event;
    if(modal) { lv_obj_delete_async(modal); modal = NULL; }
}

static void show_file(const sd_browser_entry_t * entry)
{
    modal = lv_obj_create(content);
    lv_obj_remove_style_all(modal);
    lv_obj_set_size(modal, CONFIG_SCREEN_W, CONFIG_SCREEN_H);
    lv_obj_set_style_bg_color(modal, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(modal, LV_OPA_90, 0);
    lv_obj_remove_flag(modal, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_flag(modal, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * name = text(modal, entry->name, 85, 165, CONFIG_SCREEN_W - 110, 60);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    char size[32];
    bytes_text(entry->size_bytes, size, sizeof(size));
    lv_obj_t * detail = text(modal, "", 85, 245, CONFIG_SCREEN_W - 110, 50);
    lv_label_set_text_fmt(detail, i18n_get(I18N_SD_FILE_SIZE_FMT), size);
    lv_obj_t * close = lv_button_create(modal);
    lv_obj_set_pos(close, 150, 320);
    lv_obj_set_size(close, 180, 45);
    lv_obj_t * label = text(close, i18n_get(I18N_SD_CLOSE), 0, 0, 170, 32);
    lv_obj_center(label);
    lv_obj_add_event_cb(close, close_modal, LV_EVENT_CLICKED, NULL);
}

bool sd_browser_ui_back(void)
{
    if(modal) { close_modal(NULL); return true; }
    if(!strcmp(current_path, MAP_SD_MOUNT_POINT)) return false;
    sd_browser_parent_path(current_path);
    current_page = 0;
    request_page();
    return true;
}

static void activate(int index)
{
    if(modal) { close_modal(NULL); return; }
    if(index == SD_CONTROL_PARENT) { sd_browser_ui_back(); return; }
    if(index == SD_CONTROL_REFRESH) { request_page(); return; }
    if(loading) return;
    if(index == SD_CONTROL_PREVIOUS && current_page > 0) { --current_page; request_page(); }
    else if(index == SD_CONTROL_NEXT && shown.has_more) { ++current_page; request_page(); }
    else if(index >= SD_CONTROL_COUNT && (unsigned)(index - SD_CONTROL_COUNT) < shown.count) {
        const sd_browser_entry_t * entry = &shown.entries[index - SD_CONTROL_COUNT];
        if(entry->directory) {
            char next[SD_BROWSER_PATH_MAX];
            if(!sd_browser_join_path(current_path, entry->name, next, sizeof(next))) {
                lv_obj_set_size(info_label, SD_CONTENT_W, 78);
                lv_obj_add_flag(total_value_label, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(used_label, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(used_value_label, LV_OBJ_FLAG_HIDDEN);
                lv_label_set_text(info_label, i18n_get(I18N_SD_PATH_TOO_LONG));
                return;
            }
            snprintf(current_path, sizeof(current_path), "%s", next);
            current_page = 0;
            request_page();
        }
        else show_file(entry);
    }
}

static void clicked(lv_event_t * event)
{
    selected = (int)(intptr_t)lv_event_get_user_data(event);
    activate(selected);
    focus();
}

void sd_browser_ui_move(int direction)
{
    if(modal) return;
    int count = SD_CONTROL_COUNT + (int)shown.count;
    selected = (selected + direction + count) % count;
    focus();
    if(selected >= SD_CONTROL_COUNT) lv_obj_scroll_to_view(controls[selected], LV_ANIM_OFF);
}

void sd_browser_ui_confirm(void) { activate(selected); }

static void lifecycle(lv_event_t * event)
{
    if(lv_event_get_target(event) != root) return;
    lv_event_code_t code = lv_event_get_code(event);
    if(code == LV_EVENT_SCREEN_LOADED) {
        request_page();
        if(!poll_timer) poll_timer = lv_timer_create(poll, 100, NULL);
    }
    else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(poll_timer) { lv_timer_delete(poll_timer); poll_timer = NULL; }
        if(code == LV_EVENT_DELETE) modal = NULL;
        else close_modal(NULL);
    }
}

void sd_browser_ui_init(lv_obj_t * screen, lv_obj_t * page)
{
    root = screen;
    content = page;
    modal = NULL;
    selected = SD_CONTROL_REFRESH;
    current_page = 0;
    shown = (sd_browser_result_t){0};
    snprintf(current_path, sizeof(current_path), "%s", MAP_SD_MOUNT_POINT);
    info_label = text(page, "", SD_CONTENT_X, SD_INFO_Y, SD_CONTENT_W, 78);
    total_value_label = text(page, "", 157, SD_INFO_Y + 4, 103, 24);
    lv_obj_set_style_text_font(total_value_label, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(total_value_label, LV_OBJ_FLAG_HIDDEN);
    used_label = text(page, "", 275, SD_INFO_Y, 88, 30);
    lv_obj_add_flag(used_label, LV_OBJ_FLAG_HIDDEN);
    used_value_label = text(page, "", 365, SD_INFO_Y + 4, 90, 24);
    lv_obj_set_style_text_font(used_value_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(used_value_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_add_flag(used_value_label, LV_OBJ_FLAG_HIDDEN);
    path_label = text(page, "/", SD_CONTENT_X, SD_PATH_Y, SD_CONTENT_W, 30);
    lv_label_set_long_mode(path_label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    empty_label = text(page, i18n_get(I18N_SD_EMPTY), SD_CONTENT_X, 220, SD_CONTENT_W, 60);
    lv_obj_add_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    for(int i = 0; i < SD_CONTROL_COUNT + SD_BROWSER_PAGE_SIZE; ++i) {
        lv_obj_t * button = lv_button_create(page);
        controls[i] = button;
        lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_pad_all(button, 0, 0);
        lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        if(i < SD_CONTROL_COUNT) {
            int x = SD_CONTENT_X + i * (SD_CONTROL_W + SD_CONTROL_GAP);
            lv_obj_set_pos(button, x, SD_CONTROL_Y);
            lv_obj_set_size(button, SD_CONTROL_W, SD_CONTROL_H);
            if(i == SD_CONTROL_PARENT) {
                lv_obj_set_style_bg_color(button, lv_color_hex(0x0369A1), 0);
                lv_obj_set_style_border_width(button, 2, 0);
                lv_obj_set_style_border_color(button, lv_color_hex(0x38BDF8), 0);
                lv_obj_set_style_radius(button, 10, 0);
                lv_obj_t * label = text(button, i18n_get(I18N_SD_PARENT), 0, 0, SD_CONTROL_W, 30);
                lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_center(label);
            }
            else {
                const char * value = i18n_get(i == SD_CONTROL_PREVIOUS ? I18N_SD_PREVIOUS :
                                             i == SD_CONTROL_NEXT ? I18N_SD_NEXT : I18N_SD_REFRESH);
                lv_obj_t * label = text(button, value, 0, 0, SD_CONTROL_W, 30);
                lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_center(label);
            }
        }
        else {
            int index = i - SD_CONTROL_COUNT;
            int row_step = (SD_FILE_LIST_BOTTOM - SD_FILE_LIST_Y) / SD_BROWSER_PAGE_SIZE;
            lv_obj_set_pos(button, SD_CONTENT_X, SD_FILE_LIST_Y + index * row_step);
            lv_obj_set_size(button, SD_CONTENT_W, row_step - 4);
            names[index] = text(button, "", 8, 7, CONFIG_SCREEN_W - 232, 26);
            lv_label_set_long_mode(names[index], LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
            sizes[index] = text(button, "", CONFIG_SCREEN_W - 220, 9, 100, 24);
            lv_obj_set_style_text_font(sizes[index], &app_font_22, 0);
            lv_obj_set_style_text_align(sizes[index], LV_TEXT_ALIGN_RIGHT, 0);
            lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_obj_add_event_cb(screen, lifecycle, LV_EVENT_ALL, NULL);
    focus();
}
