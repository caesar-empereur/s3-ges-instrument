#include "recovery.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp32-hal.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <unistd.h>
#include "nvs.h"
#include <cstdio>
#include <cstring>

namespace recovery {
namespace {
constexpr uint32_t magic = 0x53334701; // change with the RTC layout
constexpr unsigned history_size = 4;
constexpr unsigned touch_error = 1000;
constexpr char tag[] = "recovery";
struct Snapshot {
    uint32_t signature, streak, beat_ms, free_internal, largest, free_psram;
    int32_t page, core;
    uint32_t pc, trace[6];
    Stage stage;
    char build[17];
};
struct Event {
    uint32_t sequence, reason;
    Snapshot state;
};
RTC_NOINIT_ATTR Snapshot live;
Snapshot prior;
Event history[history_size];
uint32_t newest;
esp_reset_reason_t reason;
bool fault, retained;
void diagnostic_hold() {
    stage(Stage::diagnostic);
    ESP_LOGE(tag,"Repeated short boots, peripherals suspended until reset");
    for(;;) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

const char *stage_name(Stage stage) {
    static const char *const names[] = {
        "config","touch","display","resources","sensors","audio","selftest",
        "radio","inputs","slide","power","buttons","ui","diagnostic"
    };
    auto index = static_cast<uint32_t>(stage);
    return index < sizeof(names)/sizeof(*names) ? names[index] : "unknown";
}

const char *reason_name(unsigned code) {
    switch(code) {
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_TASK_WDT: return "task_wdt";
        case ESP_RST_INT_WDT: return "interrupt_wdt";
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_PWR_GLITCH: return "power_glitch";
        case touch_error: return "touch_unavailable";
        default: return "unknown";
    }
}

void describe(const Event &event, char *out, size_t size) {
    const Snapshot &s = event.state;
    snprintf(out,size,"S3GES/1 event=%lu reason=%s build=%.16s stage=%s last_ms=%lu "
             "page=%ld internal=%lu largest=%lu psram=%lu core=%ld pc=0x%08lx bt=%08lx,%08lx,%08lx,%08lx,%08lx,%08lx",
             (unsigned long)event.sequence,reason_name(event.reason),s.build,
             s.signature==magic ? stage_name(s.stage) : "unknown",
             (unsigned long)s.beat_ms,(long)s.page,(unsigned long)s.free_internal,
             (unsigned long)s.largest,(unsigned long)s.free_psram,(long)s.core,(unsigned long)s.pc,
             (unsigned long)s.trace[0],(unsigned long)s.trace[1],(unsigned long)s.trace[2],
             (unsigned long)s.trace[3],(unsigned long)s.trace[4],(unsigned long)s.trace[5]);
}

void save(unsigned code,const Snapshot &snapshot) {
    const unsigned slot = newest % history_size;
    Event &event = history[slot];
    event = {++newest,code,snapshot};
    char line[320];
    describe(event,line,sizeof line);
    ESP_LOGW(tag,"%s",line);
    // Never erase settings to make room for diagnostics.
    nvs_stats_t stats{};
    if(nvs_get_stats(nullptr,&stats)!=ESP_OK || stats.free_entries<64) {
        ESP_LOGW(tag,"NVS low, keeping event in RAM");
        return;
    }
    nvs_handle_t handle;
    esp_err_t err=nvs_open("s3diag",NVS_READWRITE,&handle);
    if(err==ESP_OK) {
        char key[]="event0";
        key[5]+=slot;
        err=nvs_set_blob(handle,key,&event,sizeof event);
        if(err==ESP_OK) err=nvs_commit(handle);
        nvs_close(handle);
    }
    if(err!=ESP_OK) ESP_LOGW(tag,"cannot save event: %s",esp_err_to_name(err));
}

// Read-only service. The boot history is immutable once this task starts.
// The native USB console uses IDF's polling VFS without an RX driver.
void reply() {
    unsigned count=0;
    for(const Event &e:history) if(e.sequence) ++count;
    printf("\nS3DIAG BEGIN build=%.16s reset=%d count=%u\n",live.build,int(reason),count);
    for(unsigned offset=0;offset<history_size && offset<newest;offset++) {
        const Event &e=history[(newest-1-offset)%history_size];
        if(!e.sequence) continue;
        char line[320];
        describe(e,line,sizeof line);
        printf("S3DIAG ROW %s\n",line);
    }
    printf("S3DIAG END\n");
    fflush(stdout);
}

void serve(void *) {
    constexpr char command[]="S3DIAG?";
    unsigned matched=0;
    int64_t next=0;
    for(;;) {
        char c;
        for(unsigned i=0;i<64 && read(STDIN_FILENO,&c,1)==1;i++) {
            if(c=='\r' || c=='\n') {
                if(matched==sizeof(command)-1 && esp_timer_get_time()>=next) {
                    reply();
                    next=esp_timer_get_time()+1000000;
                }
                matched=0;
            } else if(matched<sizeof(command)-1 && c==command[matched]) {
                ++matched;
            } else {
                matched=sizeof(command); // discard invalid lines, including overlong ones
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void sample(uint32_t ms) {
    constexpr uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    live.free_internal=heap_caps_get_free_size(caps);
    live.largest=heap_caps_get_largest_free_block(caps);
    live.free_psram=heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    live.beat_ms=ms;
}
} // namespace

// Arduino chains this callback to IDF. Never allocate, log or write flash in panic context.
static void IRAM_ATTR capture(arduino_panic_info_t *info,void *) {
    live.pc=reinterpret_cast<uintptr_t>(info->pc);
    live.core=info->core;
    for(unsigned i=0;i<6 && i<info->backtrace_len;i++) live.trace[i]=info->backtrace[i];
}

void begin() {
    reason=esp_reset_reason();
    fault=reason==ESP_RST_PANIC || reason==ESP_RST_TASK_WDT ||
          reason==ESP_RST_INT_WDT || reason==ESP_RST_WDT || reason==ESP_RST_CPU_LOCKUP;
    prior=live;
    live={};
    esp_app_get_elf_sha256(live.build,sizeof live.build);
    retained=fault && prior.signature==magic && prior.streak<=4 &&
             memcmp(prior.build,live.build,sizeof live.build)==0;
    if(!retained) { prior={}; prior.page=prior.core=-1; }
    live.page=live.core=-1;
    live.streak=retained && prior.beat_ms<60000 ? (prior.streak<4 ? prior.streak+1 : 4) : 0;
    live.signature=magic;
    set_arduino_panic_handler(capture,nullptr);
    // Existing local sdkconfig files predate the panic default.
    esp_task_wdt_config_t cfg{};
    cfg.timeout_ms=5000;
    cfg.idle_core_mask=(1u<<portNUM_PROCESSORS)-1;
    cfg.trigger_panic=true;
    ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&cfg));
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
    ESP_LOGI(tag,"TWDT 5000 ms, loop + idle, reset=%d streak=%lu",int(reason),(unsigned long)live.streak);
    checkpoint(Stage::config);
    if(live.streak>=4) {
        // Do not touch NVS again if the diagnostic boot itself failed.
        history[0]={++newest,static_cast<unsigned>(reason),prior};
        start_export();
        diagnostic_hold();
    }
}

void stage(Stage value) { live.stage=value; }

void checkpoint(Stage value) {
    stage(value);
    sample(esp_timer_get_time()/1000);
    ESP_ERROR_CHECK(esp_task_wdt_reset());
}

void load_history() {
    nvs_handle_t handle;
    if(nvs_open("s3diag",NVS_READONLY,&handle)==ESP_OK) {
        for(unsigned i=0;i<history_size;i++) {
            char key[]="event0";
            key[5]+=i;
            size_t length=sizeof(Event);
            Event &e=history[i];
            if(nvs_get_blob(handle,key,&e,&length)!=ESP_OK || length!=sizeof(Event)
               || (e.sequence-1)%history_size!=i) e={};
            if(e.sequence>newest) newest=e.sequence;
        }
        nvs_close(handle);
    }
    if(fault || reason==ESP_RST_BROWNOUT || reason==ESP_RST_PWR_GLITCH) save(reason,prior);
    if(live.streak>=3) {
        start_export();
        diagnostic_hold();
    }
}

bool skip_touch() {
    return retained && live.streak>=2 && prior.stage==Stage::touch;
}

void touch_failed() { save(touch_error,live); }

void start_export() {
    if(xTaskCreate(serve,"fault_usb",4096,nullptr,1,nullptr)!=pdPASS)
        ESP_LOGW(tag,"USB worker unavailable, history retained");
}

void heartbeat(int page) {
    live.page=page;
    stage(Stage::inputs);
    uint32_t ms=esp_timer_get_time()/1000;
    if(ms-live.beat_ms>=1000) {
        sample(ms);
        if(ms>=60000) live.streak=0;
    }
    ESP_ERROR_CHECK(esp_task_wdt_reset());
}
} // namespace recovery
