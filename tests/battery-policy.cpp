#include "../components/lib/BATTERY/battery-policy.h"
#include "../components/lib/button/button-input.h"
#include <cassert>

int main() {
    battery_plug_t plug{};
    battery_status_t input{};
    auto frame = [&](uint32_t now, bool shutdown=false) {
        return battery_plug_step(&plug, &input, now, shutdown);
    };
    assert(!frame(0));
    input.external_power_known = input.external_power_present = true;
    assert(frame(100) && frame(2099) && !frame(2100));
    input.external_power_known = false;
    assert(!frame(2200));
    input.external_power_known = true;
    assert(!frame(2300));
    input.external_power_present = false;
    assert(!frame(2500));
    input.external_power_present = true;
    assert(frame(2800) && !frame(2900,true) && !frame(3000));
    input.external_power_present = false;
    assert(!frame(3300));
    input.external_power_present = true;
    assert(frame(3500));
    input.external_power_present = false;
    assert(!frame(3600));
    input.external_power_present = true;
    assert(frame(UINT32_MAX-999) && frame(999) && !frame(1000));
    battery_policy_t p{};
    battery_status_t s{};
    s.state = BATTERY_STATE_PRESENT_ESTIMATED;
    s.external_power_known = s.discharging = true;
    s.voltage_mv = 3300;
    auto sample = [&](int percent) {
        s.percent = percent;
        battery_policy_step(&p, &s);
    };
    sample(10);
    assert(!s.low_warning);
    for(int i=0; i<61; i++) {
        sample(9);
        assert(s.low_warning == (i%60 < 3));
    }
    for(int i=0; i<8; i++) sample(2);
    assert(!s.shutdown_warning && !p.critical_samples);
    for(int i=1; i<=6; i++) {
        sample(i%2);
        assert(p.critical_samples == i && s.shutdown_warning == (i>=2));
    }
    const auto good = s;
    auto inhibit = [&]() {
        assert(!battery_critical(&s));
        for(int i=0;i<8;i++) sample(0);
        assert(!p.critical_samples && !s.shutdown_warning);
        s = good;
        sample(1);
        assert(p.critical_samples == 1);
    };
    s.external_power_present = true; inhibit();
    s.external_power_known = false; inhibit();
    s.discharging = false; inhibit();
    s.state = BATTERY_STATE_ABSENT; inhibit();
    s.state = BATTERY_STATE_UNKNOWN; inhibit();
    s.voltage_mv = 0; inhibit();
    s.voltage_mv = 4050; inhibit();

    board_keys::Power key;
    for(uint32_t t=0; t<4500; t+=5) {
        uint32_t now = 0xffffff00u+t;
        assert(key.sample(t<3500,now) == board_keys::Action::none);
        assert((key.held_ms(now)>=1200) == (t>=1220 && t<3520));
    }
}
