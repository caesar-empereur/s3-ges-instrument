#include <Arduino.h>
#include "flight-recorder.h"
#include "../map/map-sd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

struct Record { FlightSample imu; uint32_t dropped; };
static QueueHandle_t records;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

static FlightRecorderStatus status;
static uint64_t started_us, stopped_us, last_sample_us;
static uint32_t submitting;

bool flight_recorder_start(void)
{
    portENTER_CRITICAL(&lock);
    const bool ok = records && !status.task_error && !status.requested && !status.stopping;
    if(ok) {
        status = {};
        status.requested = true;
        started_us = (uint64_t)esp_timer_get_time();
        stopped_us = last_sample_us = 0;
    }
    portEXIT_CRITICAL(&lock);
    return ok;
}

void flight_recorder_stop(void)
{
    portENTER_CRITICAL(&lock);
    if(status.requested) {
        status.requested = false;
        status.stopping = true;
        stopped_us = (uint64_t)esp_timer_get_time();
    }
    portEXIT_CRITICAL(&lock);
}

FlightRecorderStatus flight_recorder_status()
{
    portENTER_CRITICAL(&lock);
    FlightRecorderStatus copy = status;
    const uint64_t end = status.requested ? (uint64_t)esp_timer_get_time() : stopped_us;
    copy.elapsed_s = started_us && end >= started_us ? (uint32_t)((end - started_us) / 1000000) : 0;
    copy.sample_age_ms = last_sample_us ? (uint32_t)(((uint64_t)esp_timer_get_time() - last_sample_us) / 1000) : UINT32_MAX;
    portEXIT_CRITICAL(&lock);
    return copy;
}

static FILE * open_log(char * path, size_t size)
{
    if(map_sd_mount_once() != ESP_OK) return nullptr;
    if(mkdir(MAP_SD_MOUNT_POINT "/flight-log", 0775) != 0 && errno != EEXIST) return nullptr;
    struct stat st;
    for(unsigned i = 0; i < 10000; ++i) {
        snprintf(path, size, MAP_SD_MOUNT_POINT "/flight-log/imu-%04u.csv", i);
        if(stat(path, &st) == 0) continue;
        if(errno != ENOENT) return nullptr;
        FILE * file = fopen(path, "w");
        if(!file) return nullptr;
        const int n = fprintf(file,
            "# QMI8658; sensor axes; accel_range=4g; gyro_range=512dps; nominal_log_hz=50; firmware_build=" __DATE__ " " __TIME__ "\n"
            "time_us,dt_s,raw_ax,raw_ay,raw_az,raw_temp,raw_gx,raw_gy,raw_gz,"
            "ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,roll_deg,pitch_deg,kp,acc_used,fusion,reset_state,timing_gap,"
            "temperature_c,read_errors,dropped,yaw_relative_deg\n");
        if(n > 0 && fflush(file) == 0 && fsync(fileno(file)) == 0) return file;
        fclose(file);
        return nullptr;
    }
    return nullptr;
}

static void worker(void *)
{
    Record r;
    FILE * file = nullptr;
    char filename[96] = {};
    uint32_t retry_ms = 0, flush_ms = 0;
    bool retry = false;
    unsigned rows = 0;
    for(;;) {
        if(xQueueReceive(records, &r, pdMS_TO_TICKS(250)) != pdTRUE) {
            // Stop excludes new producers. Allow an already accepted producer
            // to finish enqueueing before declaring the queue drained.
            portENTER_CRITICAL(&lock);
            const bool finish = status.stopping && submitting == 0;
            portEXIT_CRITICAL(&lock);
            if(finish && uxQueueMessagesWaiting(records) == 0) {
                bool ok = true;
                if(file) {
                    ok = fflush(file) == 0;
                    if(fsync(fileno(file)) != 0) ok = false;
                    if(fclose(file) != 0) ok = false;
                    file = nullptr;
                }
                retry = false;
                rows = 0;
                portENTER_CRITICAL(&lock);
                if(!ok) ++status.write_errors;
                status.running = false;
                status.stopping = false;
                portEXIT_CRITICAL(&lock);
            }
            else if(file && millis() - flush_ms >= 1000) {
                const bool ok = fflush(file) == 0 && fsync(fileno(file)) == 0;
                flush_ms = millis();
                if(!ok) {
                    fclose(file); file = nullptr; retry = true; retry_ms = millis();
                    portENTER_CRITICAL(&lock);
                    status.running = false; ++status.write_errors;
                    portEXIT_CRITICAL(&lock);
                }
            }
            continue;
        }
        if(!file && (!retry || millis() - retry_ms >= 5000)) {
            file = open_log(filename, sizeof(filename));
            retry = !file;
            retry_ms = millis();
            if(file) { rows = 0; flush_ms = millis(); ESP_LOGI("flight_log", "Recording %s", filename); }
            else {
                portENTER_CRITICAL(&lock);
                ++status.write_errors;
                portEXIT_CRITICAL(&lock);
            }
        }
        if(!file) {
            portENTER_CRITICAL(&lock);
            ++status.dropped;
            status.running = false;
            portEXIT_CRITICAL(&lock);
            continue;
        }
        const FlightSample & s = r.imu;
        bool ok = fprintf(file,
            "%llu,%.6f,%d,%d,%d,%d,%d,%d,%d,"
            "%.6f,%.6f,%.6f,%.5f,%.5f,%.5f,%.4f,%.4f,%.5f,%u,%u,%u,%u,"
            "%.2f,%lu,%lu,%.4f\n",
            (unsigned long long)s.time_us, (double)s.dt_s,
            s.raw[0],s.raw[1],s.raw[2],s.raw[3],s.raw[4],s.raw[5],s.raw[6],
            (double)s.acc_g[0],(double)s.acc_g[1],(double)s.acc_g[2],
            (double)s.gyro_dps[0],(double)s.gyro_dps[1],(double)s.gyro_dps[2],
            (double)s.roll_deg,(double)s.pitch_deg,(double)s.kp,
            (unsigned)s.acc_used,(unsigned)s.fusion,(unsigned)s.reset_state,(unsigned)s.timing_gap,
            (double)s.temperature_c,(unsigned long)s.read_errors,
            (unsigned long)r.dropped,(double)s.yaw) > 0;
        if(ok) ++rows;
        if(ok && millis() - flush_ms >= 1000) {
            ok = fflush(file) == 0 && fsync(fileno(file)) == 0;
            flush_ms = millis();
        }
        // Bound each file (~5 minutes); never overwrite or delete earlier logs.
        if(!ok || rows >= 15000) {
            if(fflush(file) != 0) ok = false;
            if(fsync(fileno(file)) != 0) ok = false;
            if(fclose(file) != 0) ok = false;
            file = nullptr;
            retry = !ok;
            retry_ms = millis();
        }
        portENTER_CRITICAL(&lock);
        if(ok) ++status.written;
        else { ++status.write_errors; ++status.dropped; }
        status.running = file != nullptr;
        snprintf(status.filename, sizeof(status.filename), "%s", filename);
        portEXIT_CRITICAL(&lock);
        if(!ok) ESP_LOGE("flight_log", "Write failed; retry in 5s: %s", filename);
    }
}

void flight_recorder_init()
{
#if FLIGHT_RECORDER_ENABLED
    if(records) return;
    // Like the GPX worker, this task only writes to SD. Keep its stack and
    // queue in PSRAM so Wi-Fi management frames can still allocate DMA RAM.
    constexpr auto caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    records = xQueueCreateWithCaps(128, sizeof(Record), caps);
    if(records && xTaskCreateWithCaps(worker, "flight_log", 6144, nullptr, 1, nullptr, caps) == pdPASS) return;
    if(records) { vQueueDeleteWithCaps(records); records = nullptr; }
    portENTER_CRITICAL(&lock);
    status.task_error = true;
    portEXIT_CRITICAL(&lock);
    ESP_LOGE("flight_log", "Cannot create recorder task/queue");
#else
    portENTER_CRITICAL(&lock);
    status.task_error = true;
    portEXIT_CRITICAL(&lock);
#endif
}

void flight_recorder_submit(const FlightSample & sample)
{
#if FLIGHT_RECORDER_ENABLED
    if(!records) return;
    portENTER_CRITICAL(&lock);
    if(!status.requested || sample.time_us - last_sample_us < 20000) {
        portEXIT_CRITICAL(&lock);
        return;
    }
    last_sample_us = sample.time_us;
    ++submitting;
    const uint32_t dropped = status.dropped;
    portEXIT_CRITICAL(&lock);
    Record r = {sample, dropped};
    const bool sent = xQueueSend(records, &r, 0) == pdTRUE;
    portENTER_CRITICAL(&lock);
    if(!sent) ++status.dropped;
    --submitting;
    portEXIT_CRITICAL(&lock);
#endif
}
