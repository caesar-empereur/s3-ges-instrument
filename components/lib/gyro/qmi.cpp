#include "qmi.h"
#include "qmi-diag.h"
#include "attitude-response.h"
#include "flight-recorder.h"
#include "../configui/config-save.h"
#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "nvs.h"

using imu::Vec;
static i2c_master_dev_handle_t dev;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static qmi_diag_t diag;
static ges_data_t latest;
static int64_t timestamp;
static bool remount_requested;

// The user explicitly requests a new mounting reference in the diagnostics page.
bool qmi_remount(){
    if(!config_save_set_attitude_zero({0,0,0})) return false;
    portENTER_CRITICAL(&guard);
    remount_requested=true;
    portEXIT_CRITICAL(&guard);
    return true;
}

static bool read_regs(uint8_t reg,void *buf,size_t bytes){
    return i2c_master_transmit_receive(dev,&reg,1,(uint8_t*)buf,bytes,30)==ESP_OK;
}

static bool connect(){
    auto bus=bsp_i2c_get_handle();
    for(uint8_t addr : {0x6b,0x6a}){
        if(i2c_master_probe(bus,addr,30)!=ESP_OK) continue;
        i2c_device_config_t cfg={};
        cfg.device_address=addr;
        cfg.scl_speed_hz=400000;
        if(i2c_master_bus_add_device(bus,&cfg,&dev)!=ESP_OK) continue;
        uint8_t id=0;
        if(read_regs(0,&id,1) && id==5){
            // Standby, auto increment, +/-4 g, +/-512 dps, LPF, six-axis 224.2 Hz.
            const uint8_t regs[][2]={{8,0},{2,0x40},{3,0x15},{4,0x55},{6,0x11},{8,3}};
            bool ok=true;
            for(auto &pair:regs) ok &= i2c_master_transmit(dev,pair,2,30)==ESP_OK;
            if(ok){ESP_LOGI("QMI","address=0x%02x WHO_AM_I=%02x",addr,id); delay(100);return true;}
        }
        i2c_master_bus_rm_device(dev);
    }
    return false;
}

void qmi_diag_get(qmi_diag_t *d){
    portENTER_CRITICAL(&guard);
    *d=diag;
    int64_t last=timestamp;
    portEXIT_CRITICAL(&guard);
    d->connected=last && esp_timer_get_time()-last<250000;
}
ges_data_t qmi_read(){
    portENTER_CRITICAL(&guard);
    auto data=latest;
    int64_t last=timestamp;
    portEXIT_CRITICAL(&guard);
    if(!last || esp_timer_get_time()-last>250000){
        data={};
        data.attitude_status=2;
    }
    return data;
}
bool attitude_get_angles(attitude_angles_t *a){
    auto d=qmi_read();
    if(!a || d.attitude_status || !d.attitude_float_valid) return false;
    *a={d.roll_f,d.pitch_f,float(d.yaw)};
    return true;
}
bool attitude_zero_current(){
    attitude_angles_t a;
    return attitude_get_angles(&a) && config_save_set_attitude_zero(a);
}

static void sample_task(void*){
    nvs_handle_t nv;
    int8_t saved=0;
    bool storage=nvs_open("qmi",NVS_READWRITE,&nv)==ESP_OK;
    // Legacy "up" could be learned accidentally during factory flashing.
    if(storage) nvs_get_i8(nv,"manual_up",&saved);
    int8_t axis=imu::mounting_axis(saved);
    while(!connect()){
        ESP_LOGE("QMI","WHO_AM_I failed");
        delay(1500);
    }
    imu::GravityFusion fusion;
    imu::GForce meter;
    imu::AngleResponse response;
    auto &filter=fusion.attitude;
    Vec trim{};
    qmi_diag_t d={};
    d.initialized=true;
    uint32_t errors=0;
    Vec bias={},mean_g={},mean_a={};
    float gyro_m2=0,acc_m2=0;
    int quiet=0;
    int64_t prev=0;
    for(;;){
        delay(5);
        portENTER_CRITICAL(&guard);
        bool reset=remount_requested;
        remount_requested=false;
        portEXIT_CRITICAL(&guard);
        if(reset){
            fusion={}; meter={}; response={}; trim={};
            axis=0;
            quiet=0;
            bias={};
            d.bias_ready=false;
            // Keep the previous setting until a valid manual sample replaces it.
        }
        int16_t raw[7];
        if(!read_regs(0x33,raw,sizeof raw)){
            ++errors; quiet=0; d.rest_confirmed=false; continue;
        }
        int64_t now=esp_timer_get_time();
        float dt=(now-prev)*1e-6f;
        prev=now;
        Vec a=Vec{float(raw[1]),float(raw[2]),float(raw[3])}*(1.f/8192);
        Vec g=Vec{float(raw[4]),float(raw[5]),float(raw[6])}*(1.f/64);
        float length=a.norm();
        unsigned turns=config_save_get(CONFIG_SAVE_ROTATION);
        // Estimate scatter independently of the unknown DC offset. This board
        // reads about +15 dps on X when motionless; an absolute 3 dps gate
        // before calibration would prevent it from ever acquiring a bias.
        constexpr int samples=240;
        if(d.bias_ready || dt>.05f || fabsf(length-1)>.18f || g.norm()>35.f){
            quiet=0;
            d.rest_confirmed=false;
        }else{
            if(!quiet){
                mean_g={}; mean_a={};
                gyro_m2=acc_m2=0;
            }
            ++quiet;
            Vec dg=g+mean_g*(-1), da=a+mean_a*(-1);
            mean_g=mean_g+dg*(1.f/quiet);
            mean_a=mean_a+da*(1.f/quiet);
            gyro_m2+=dg.dot(g+mean_g*(-1));
            acc_m2+=da.dot(a+mean_a*(-1));
            if(quiet==samples){
                d.rest_confirmed=gyro_m2/samples<2.25f && acc_m2/samples<.0004f &&
                    mean_a.norm()>.85f;
                if(d.rest_confirmed && !d.bias_ready){
                    if(!axis){
                        axis=imu::manual_mount(mean_a,turns);
                        if(axis && (!storage || nvs_set_i8(nv,"manual_up",axis)!=ESP_OK ||
                                    nvs_commit(nv)!=ESP_OK))
                            ESP_LOGW("QMI","Manual mounting active but not saved");
                    }
                    if(axis){
                        bias=mean_g;
                        d.bias_ready=true;
                        fusion.align(imu::body(mean_a,axis));
                        ESP_LOGI("QMI","up axis %d, gyro bias %.3f %.3f %.3f",axis,bias.x,bias.y,bias.z);
                    }
                }
                quiet=0;
            }
        }

        d.a[0]=a.x; d.a[1]=a.y; d.a[2]=a.z;
        d.g[0]=g.x; d.g[1]=g.y; d.g[2]=g.z;
        d.sample_count++;
        d.fusion_enabled=config_save_get(CONFIG_SAVE_ATTITUDE_FUSION)==ATTITUDE_FUSION_ON;
        ges_data_t data={};
        data.attitude_status=1;
        // Live accelerometer preview even before the stationary window completes.
        int active_axis=imu::mounting_axis(axis);
        bool clipped=false;
        for(int i=1;i<=6;i++) if(abs((int)raw[i])>=32760) clipped=true;
        if(!d.bias_ready && length>.1f && !clipped){
            Vec v=response.sample(filter.angles(imu::body(a,active_axis),false,turns),dt,turns,g);
            data.roll_f=v.x; data.pitch_f=v.y;
            data.roll=lroundf(v.x); data.pitch=lroundf(v.y);
            data.attitude_float_valid=1;
        }
        if(d.bias_ready){
            Vec acc=imu::body(a,axis);
            Vec rate=imu::body(g+bias*(-1),axis)+trim*(-1);
            Vec residual{};
            if(fusion.step(acc,rate,dt,(uint32_t)(now/1000),clipped,residual)){
                trim=trim+residual;
                // Correct long-term gyro drift only near the static 1 g norm.
                if(fabsf(fusion.gravity-1.f)<.012f) meter.up=filter.up();
            }
            if(!clipped && dt>0 && dt<.05f){
                Vec point=meter.sample(acc,rate,filter.up(),dt,turns);
                data.g_right=point.x;
                data.g_forward=-point.y;
                data.g_valid=true;
            }else meter={};
            d.rest_confirmed=fusion.long_rest.stationary;
            float kp=d.fusion_enabled?fusion.kp:0;
            Vec v;
            if(d.fusion_enabled){
                v=filter.angles({},true,turns);
                response.rotation=4;
            }else if(length>.1f && !clipped){
                v=response.sample(filter.angles(acc,false,turns),dt,turns,rate);
            }else{
                v=response.value;
                v.z=filter.angles({},true,turns).z;
            }
            data.roll_f=v.x; data.pitch_f=v.y;
            data.roll=lroundf(v.x); data.pitch=lroundf(v.y);
            data.yaw=(360+lroundf(v.z))%360;
            data.attitude_float_valid=1;
            data.attitude_status=0;
            FlightSample s={};
            s.time_us=now; s.dt_s=dt; s.temperature_c=raw[0]/256.f;
            for(int i=0;i<3;i++){
                s.raw[i]=raw[i+1]; s.raw[i+4]=raw[i+4];
                s.acc_g[i]=d.a[i]; s.gyro_dps[i]=d.g[i];
            }
            s.raw[3]=raw[0]; s.read_errors=errors;
            s.roll_deg=v.x; s.pitch_deg=v.y; s.yaw=data.yaw;
            s.fusion=d.fusion_enabled; s.kp=kp; s.acc_used=kp>0; s.timing_gap=dt>=.05f;
            flight_recorder_submit(s);
        }
        static int64_t next_log;
        static unsigned last_turns=4;
        static int64_t trace_until;
        if(turns!=last_turns){
            last_turns=turns;
            trace_until=now+8000000;
            next_log=0;
            ESP_LOGI("QMI","rotation=%u up=%d",turns*90,imu::screen_axis(active_axis,turns));
        }
        if(now>=next_log){
            ESP_LOGI("QMI","n=%lu err=%lu acc=%.3f %.3f %.3f gyro=%.2f %.2f %.2f quiet=%d axis=%d rot=%u r=%.1f p=%.1f fusion=%d",
              (unsigned long)d.sample_count,(unsigned long)errors,a.x,a.y,a.z,g.x,g.y,g.z,quiet,axis,turns*90,data.roll_f,data.pitch_f,d.fusion_enabled);
            next_log=now+(d.sample_count<4000 || now<trace_until ? 1000000 : 10000000);
        }
        portENTER_CRITICAL(&guard);
        latest=data; diag=d; diag.temperature_c=raw[0]/256.f; timestamp=now;
        portEXIT_CRITICAL(&guard);
    }
}
void qmi_start(){
    if(xTaskCreatePinnedToCore(sample_task,"qmi",6144,nullptr,5,nullptr,0)!=pdPASS)
        ESP_LOGE("QMI","cannot create sampling task");
}
