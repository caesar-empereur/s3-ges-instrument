#include "battery.h"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
static i2c_master_dev_handle_t pmu;
static battery_status_t status;

bool battery_init(void)
{
    i2c_master_bus_handle_t bus=bsp_i2c_get_handle();
    i2c_device_config_t cfg={.device_address=0x34,.scl_speed_hz=400000};
    return i2c_master_probe(bus,0x34,30)==ESP_OK &&
           i2c_master_bus_add_device(bus,&cfg,&pmu)==ESP_OK;
}

static bool read_pmu(uint8_t reg,uint8_t *data,size_t n)
{
    return i2c_master_transmit_receive(pmu,&reg,1,data,n,30)==ESP_OK;
}

// Read the AXP2101 gauge without modifying any power or charging settings.
void battery_poll(void)
{
    static int64_t next;
    int64_t now=esp_timer_get_time();
    if(!pmu || now<next) return;
    next=now+1000000;
    uint8_t flags[2],mv[2],pct;
    battery_status_t sample={.revision=status.revision+1};
    if(read_pmu(0,flags,2)){
        sample.external_power_known=true;
        sample.external_power_present=(flags[0]&32) && !(flags[1]&8);
        if(!(flags[0]&8)) sample.state=BATTERY_STATE_ABSENT;
        else if(read_pmu(0x34,mv,2) && read_pmu(0xa4,&pct,1) && pct<=100){
            sample.voltage_mv=sample.sample_voltage_mv=((mv[0]&31)<<8)|mv[1];
            if(sample.voltage_mv>0){
                sample.percent=pct;
                sample.state=BATTERY_STATE_PRESENT_ESTIMATED;
            }
        }
    }
    status=sample;
}
battery_status_t battery_get_status(void){return status;}
