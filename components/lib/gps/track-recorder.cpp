#include <Arduino.h>
#include "track-recorder.h"
#include "../configui/config-save.h"
#include "../map/map-sd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>

struct TrackInput {
    gps_data_t gps;
    bool enabled;
    uint32_t generation;
    uint32_t started_ms;
    uint32_t interval_s;
    uint32_t captured_ms;
};
static QueueHandle_t queue;
static bool manual_active;
static uint32_t generation;
static uint32_t manual_started_ms;
static portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;
static track_status_t status;
static const char footer[] = "</trkseg></trk></gpx>\n";

uint32_t track_recorder_interval_seconds(uint8_t index)
{
    static const uint32_t seconds[] = {5, 10, 30, 60, 120, 300};
    return seconds[index < CONFIG_TRACK_INTERVAL_COUNT ? index : 3];
}

void track_recorder_set_manual(bool enabled)
{
    if(manual_active == enabled) return;
    manual_active = enabled;
    if(enabled) {
        manual_started_ms = millis();
        ++generation; // Even a quick stop/start must create a separate session.
    }
}

bool track_recorder_manual_active(void) { return manual_active; }

track_status_t track_recorder_status(void)
{
    portENTER_CRITICAL(&status_lock);
    track_status_t copy = status;
    portEXIT_CRITICAL(&status_lock);
    return copy;
}

static void publish(const track_status_t & value)
{
    portENTER_CRITICAL(&status_lock);
    status = value;
    portEXIT_CRITICAL(&status_lock);
}

/* Every successful point leaves a closed, readable GPX file. The next point
 * replaces only the closing tags; files are flushed and closed each time. */
static bool write_point(track_status_t & s, long & offset, const gps_data_t & gps)
{
    if(map_sd_mount_once() != ESP_OK) return false;
    bool new_file = s.filename[0] == '\0';
    if(new_file) {
        char stamp[20];
        snprintf(stamp, sizeof(stamp), "%.4s%.2s%.2s-%.2s%.2s%.2s", gps.utc_time,
                 gps.utc_time + 5, gps.utc_time + 8, gps.utc_time + 11,
                 gps.utc_time + 14, gps.utc_time + 17);
        struct stat st;
        unsigned suffix;
        for(suffix = 0; suffix < 10000; ++suffix) {
            snprintf(s.filename, sizeof(s.filename), MAP_SD_MOUNT_POINT "/track-%s-%04u.gpx", stamp, suffix);
            if(stat(s.filename, &st) != 0) {
                if(errno == ENOENT) break;
                s.filename[0] = '\0';
                return false;
            }
        }
        if(suffix == 10000) { s.filename[0] = '\0'; return false; }
    }
    FILE * file = fopen(s.filename, new_file ? "w+" : "r+");
    if(!file) { if(new_file) s.filename[0] = '\0'; return false; }
    bool ok = true;
    if(new_file) {
        ok = fprintf(file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                     "<gpx version=\"1.1\" creator=\"s3-ges-instrument\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
                     "<trk><name>GPS track</name><trkseg>\n") > 0;
        offset = ftell(file);
    }
    ok = ok && offset >= 0 && fseek(file, offset, SEEK_SET) == 0;
    // utc_time is the existing UI's China time. Explicit +08:00 preserves the instant.
    if(ok) ok = fprintf(file, "<trkpt lat=\"%.7f\" lon=\"%.7f\"><ele>%.2f</ele>"
                        "<time>%.10sT%.8s+08:00</time></trkpt>\n",
                        (double)gps.latitude, (double)gps.longitude, (double)gps.altitude_m,
                        gps.utc_time, gps.utc_time + 11) > 0;
    long next_offset = ftell(file);
    if(ok) ok = next_offset >= 0 && fputs(footer, file) >= 0;
    if(fflush(file) != 0) ok = false;
    if(ok && fsync(fileno(file)) != 0) ok = false;
    if(fclose(file) != 0) ok = false;
    if(ok) { offset = next_offset; ++s.points; }
    return ok;
}

static void recorder_worker(void *)
{
    TrackInput in;
    track_status_t s = {};
    uint32_t last_generation = UINT32_MAX, started_ms = 0, last_point_ms = 0;
    uint32_t retry_ms = 0;
    bool enabled = false, has_point = false, retry_pending = false;
    bool lost_fix = false;
    long offset = 0;
    char last_time[20] = {};
    for(;;) {
        if(xQueueReceive(queue, &in, portMAX_DELAY) != pdTRUE) continue;
        if(last_generation != in.generation) {
            s = {};
            last_generation = in.generation;
            enabled = false;
            has_point = retry_pending = lost_fix = false;
            last_time[0] = '\0';
        }
        if(!in.enabled) {
            enabled = false;
            s.state = TRACK_STOPPED;
            publish(s);
            continue;
        }
        if(!enabled) {
            enabled = true;
            started_ms = in.started_ms;
        }
        s.elapsed_s = (millis() - started_ms) / 1000;
        bool fix = in.gps.fix_valid && in.gps.altitude_valid && in.gps.utc_time[0] &&
                   millis() - in.captured_ms < 2500 && isfinite(in.gps.latitude) &&
                   isfinite(in.gps.longitude) && isfinite(in.gps.altitude_m) &&
                   (has_point || (int32_t)(in.gps.fix_updated_ms - started_ms) >= 0);
        if(!fix) {
            lost_fix = has_point;
            s.state = TRACK_WAIT_GPS;
            publish(s);
            continue;
        }
        s.state = retry_pending ? TRACK_SD_ERROR : TRACK_RECORDING;
        uint32_t now = millis();
        if(retry_pending && now - retry_ms < 5000) { publish(s); continue; }
        if((!has_point || lost_fix || now - last_point_ms >= in.interval_s * 1000) &&
           strcmp(last_time, in.gps.utc_time) != 0) {
            // Split tracks across GPS outages rather than drawing a fictitious line.
            if(lost_fix) { s.filename[0] = '\0'; lost_fix = false; }
            if(write_point(s, offset, in.gps)) {
                s.state = TRACK_RECORDING;
                has_point = true;
                retry_pending = false;
                last_point_ms = now;
                snprintf(last_time, sizeof(last_time), "%s", in.gps.utc_time);
            }
            else {
                ESP_LOGE("track", "SD write failed: %s", s.filename);
                s.state = TRACK_SD_ERROR;
                // Preserve the failed file for recovery, retry into a new file.
                s.filename[0] = '\0';
                retry_pending = true;
                retry_ms = now;
            }
        }
        publish(s);
    }
}

void track_recorder_init(void)
{
    if(queue) return;
    queue = xQueueCreate(1, sizeof(TrackInput));
    if(queue && xTaskCreateWithCaps(recorder_worker, "gpx_record", 8192, nullptr, 1, nullptr,
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) return;
    if(queue) { vQueueDelete(queue); queue = nullptr; }
    track_status_t failed = {};
    failed.state = TRACK_TASK_ERROR;
    publish(failed);
}

void track_recorder_update(const gps_data_t & gps)
{
    if(!queue) return;
    static uint32_t last_submit, auto_started_ms;
    static uint8_t last_mode = TRACK_MANUAL;
    uint32_t now = millis();
    uint8_t mode = config_save_get(CONFIG_SAVE_TRACK_MODE);
    if(mode != last_mode) {
        manual_active = false;
        ++generation;
        auto_started_ms = now;
        last_mode = mode;
    }
    if(now - last_submit < 250) return;
    last_submit = now;
    TrackInput in = {};
    in.gps = gps;
    in.enabled = mode == TRACK_AUTO || manual_active;
    in.generation = generation;
    in.started_ms = mode == TRACK_AUTO ? auto_started_ms : manual_started_ms;
    in.interval_s = track_recorder_interval_seconds(config_save_get(CONFIG_SAVE_TRACK_INTERVAL));
    in.captured_ms = now;
    xQueueOverwrite(queue, &in);
}
