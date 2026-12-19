#pragma once
#include <stdint.h>

namespace board_keys {
enum class Action : uint8_t { none, left, right, confirm, back };

struct Contact {
    bool raw=false, down=false;
    uint32_t changed=0;
    constexpr bool update(bool level, uint32_t now) {
        if(level!=raw) { raw=level; changed=now; }
        if(raw==down || now-changed<20) return false;
        down=raw;
        return true;
    }
};

struct Power {
    Contact key;
    bool pending=false, second=false;
    uint32_t pressed=0, released=0;
    constexpr uint32_t held_ms(uint32_t now) const {
        return key.down ? now-pressed : 0;
    }
    constexpr Action sample(bool high, uint32_t now) {
        if(key.update(high,now)) {
            if(key.down) {
                pressed=now;
                second=pending;
                pending=false;
            } else if(now-pressed>=800) {
                // Leave a held PWRON to the PMIC.
                second=false;
            } else if(second) {
                second=false;
                return Action::back;
            } else {
                released=now;
                pending=true;
            }
        }
        if(pending && !key.raw && now-released>=300) {
            pending=false;
            return Action::confirm;
        }
        return Action::none;
    }
};
}
