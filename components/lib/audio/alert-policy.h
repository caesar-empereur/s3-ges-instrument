#pragma once
#include "voice-ids.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    voice_id_t id;
    unsigned level;
    unsigned period_ms;
} alert_t;

static inline bool voice_uses_english(voice_id_t id, bool system_english)
{
    return system_english || id==VOICE_BANK || id==VOICE_NOSE ||
           id==VOICE_PULL || id==VOICE_INVERT;
}

static inline alert_t angle_alert(bool car,float pitch,float roll,float p_limit,float r_limit)
{
    alert_t none={VOICE_NONE,0,0};
    if(!isfinite(pitch)||!isfinite(roll)) return none;
    float p=fabsf(pitch)-p_limit, r=fabsf(roll)-r_limit;
    if(p<=0 && r<=0) return none;
    // Near vertical, Euler roll alone cannot distinguish inverted flight.
    if(!car && fabsf(roll)>=140 && fabsf(pitch)<60){
        alert_t inverted={VOICE_INVERT,4,70};
        return inverted;
    }
    alert_t out={VOICE_NONE,1,0};
    float excess=fmaxf(p,r);
    // Ramp pulse rate with the larger threshold excursion, not time spent tilted.
    float x=fminf(1.f,excess/(car?20.f:40.f));
    out.period_ms=10u*(unsigned)(90.f/(1.f+3.f*x+6.f*x*x)+.5f);
    float step=car?5:10;
    if(excess>=2*step) out.level=3;
    else if(excess>=step) out.level=2;
    if(r>p && (car || fabsf(pitch)<75 || p<=0)) out.id=car?VOICE_TILT:VOICE_BANK;
    else if(car) out.id=p>=10?VOICE_PITCH:(pitch>0?VOICE_UPHILL:VOICE_DOWNHILL);
    else out.id=pitch>0?VOICE_NOSE:VOICE_PULL;
    return out;
}

typedef struct { int start, end; } drive_range_t;

static inline alert_t drive_stage(float value, drive_range_t range, int step, voice_id_t id)
{
    alert_t out={VOICE_NONE,0,0};
    if(!range.start || range.end<=range.start || !isfinite(value) || value<range.start) return out;
    // Partial final steps reach maximum urgency at the selected endpoint.
    unsigned last=(range.end-range.start+step-1)/step;
    unsigned stage=value>=range.end ? last : (unsigned)(value-range.start)/step;
    float fraction=(float)stage/last;
    out.id=id;
    out.level=1+stage;
    out.period_ms=10u*(unsigned)(90.f/(1.f+2.f*fraction+7.f*fraction*fraction)+.5f);
    return out;
}

static inline alert_t drive_alert(float kmh,float rpm,drive_range_t speed_range,drive_range_t rpm_range,bool tach)
{
    alert_t speed=drive_stage(kmh,speed_range,20,VOICE_SPEED);
    alert_t rev=drive_stage(rpm,rpm_range,1000,VOICE_RPM);
    if(!speed.id) return rev;
    if(!rev.id) return speed;
    // Compare actual urgency because the two configured spans can differ.
    return rev.period_ms<speed.period_ms || (rev.period_ms==speed.period_ms && tach) ? rev : speed;
}

static inline unsigned pulse_duration(unsigned period_ms)
{
    return period_ms>=160 ? 80 : 10*((period_ms+10)/20);
}
