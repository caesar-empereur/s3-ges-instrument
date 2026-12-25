#include "battery.h"
#include "battery-policy.h"
#include "bsp/esp-bsp.h"
#include "esp_timer.h"
#include "esp_log.h"

static i2c_master_dev_handle_t pmu;
static battery_status_t status;
static battery_policy_t policy;
static bool ready;
static bool charge_verified;

static bool read_pmu(uint8_t reg, uint8_t *data, size_t n)
{
    return i2c_master_transmit_receive(pmu, &reg, 1, data, n, 30) == ESP_OK;
}

static bool set_bits(uint8_t reg, uint8_t mask)
{
    uint8_t cmd[2] = {reg, 0};
    if(!read_pmu(reg, &cmd[1], 1)) return false;
    if((cmd[1] & mask) == mask) return true;
    cmd[1] |= mask;
    return i2c_master_transmit(pmu, cmd, sizeof(cmd), 30) == ESP_OK;
}

static bool enable_measurement(void)
{
    uint8_t id;
    // Verify the PMIC before any writes.
    return read_pmu(0x03, &id, 1) && id == 0x4a &&
           set_bits(0x68, 0x01) && // battery detection
           set_bits(0x30, 0x01) && // VBAT ADC
           set_bits(0x18, 0x08);   // fuel gauge
}

static bool configure_charge_current(void)
{
    // AXP2101 REG62[4:0] = 12 for 600 mA (1C on the 600 mAh cell).
    // Preserve reserved bits and leave input, termination and thermal limits alone.
    const uint8_t mask = 0x1f, target = 0x0c;
    uint8_t cmd[2] = {0x62, 0};
    if(!read_pmu(cmd[0], &cmd[1], 1)) return false;
    if((cmd[1] & mask) != target) {
        cmd[1] = (cmd[1] & ~mask) | target;
        if(i2c_master_transmit(pmu, cmd, sizeof(cmd), 30) != ESP_OK ||
           !read_pmu(cmd[0], &cmd[1], 1) || (cmd[1] & mask) != target) return false;
    }
    ESP_LOGI("battery", "AXP2101 REG62=0x%02x, CC target 600 mA", cmd[1]);
    return true;
}

bool battery_init(void)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    i2c_device_config_t cfg = {.device_address=0x34, .scl_speed_hz=400000};
    if(!bus || i2c_master_bus_add_device(bus, &cfg, &pmu) != ESP_OK) return false;
    ready = enable_measurement();
    if(!ready) ESP_LOGW("battery", "AXP2101 unavailable, will retry");
    return ready;
}

static battery_status_t sample_pmu(void)
{
    battery_status_t s = {.revision=status.revision + 1};
    uint8_t flags[2], mv[2], pct;
    if(!ready) ready = enable_measurement();
    if(!ready || !read_pmu(0, flags, 2)) return s;
    // Recheck on battery or USB insertion. A failed write must not block monitoring.
    if(!(flags[0] & 8)) charge_verified = false;
    else if(!charge_verified || ((flags[0] & 0x20) && !status.external_power_present)) {
        charge_verified = configure_charge_current();
        if(!charge_verified) ESP_LOGW("battery", "Could not verify charge current, will retry");
    }
    s.external_power_known = true;
    // Even a current-limited VBUS should inhibit software power-off.
    s.external_power_present = (flags[0] & 0x20) != 0;
    s.discharging = (flags[1] >> 5) == 2;
    s.charging = s.external_power_present && (flags[0] & 8) && (flags[1] >> 5) == 1;
    if(!(flags[0] & 8)) s.state = BATTERY_STATE_ABSENT;
    else if(read_pmu(0x34, mv, 2) && read_pmu(0xa4, &pct, 1) && pct <= 100) {
        s.voltage_mv = s.sample_voltage_mv = ((mv[0] & 31) << 8) | mv[1];
        if(s.voltage_mv >= 2000 && s.voltage_mv <= 4600) {
            s.percent = pct;
            s.state = BATTERY_STATE_PRESENT_ESTIMATED;
        }
    }
    return s;
}

void battery_poll(void)
{
    static int64_t next, next_vbus;
    int64_t now = esp_timer_get_time();
    if(!pmu || now < next_vbus) return;
    next_vbus = now + 120000;
    // Fast plug detection must not advance the one-second shutdown policy.
    if(now < next) {
        uint8_t flags;
        if(!ready || !read_pmu(0, &flags, 1) ||
           (status.external_power_known && !!(flags & 0x20) == status.external_power_present)) return;
        status = sample_pmu();
        if(!battery_critical(&status)) policy.critical_samples = 0;
        return;
    }
    if(now - next > 1500000) policy.critical_samples = 0;
    next = next && now - next < 120000 ? next + 1000000 : now + 1000000;
    status = sample_pmu();
    battery_policy_step(&policy, &status);
}

uint32_t battery_power_key_duration_ms(void)
{
    // REG27[3:2] selects 4, 6, 8 or 10 seconds. Read once per hold.
    uint8_t timing;
    if(!ready || !read_pmu(0x27, &timing, 1)) return 4500;
    return 4000 + 2000 * ((timing >> 2) & 3);
}

bool battery_shutdown_due(void)
{
    return policy.critical_samples >= 6;
}

void battery_shutdown_if_critical(void)
{
    if(!battery_shutdown_due()) return;
    policy.critical_samples = 0;
    status = sample_pmu();
    if(!battery_critical(&status)) return;
    // REG10 bit 0 requests PMIC power-off. Never reset the gauge or the MCU.
    if(!set_bits(0x10, 1)) ESP_LOGW("battery", "PMIC shutdown command failed");
}

battery_status_t battery_get_status(void)
{
    return status;
}
