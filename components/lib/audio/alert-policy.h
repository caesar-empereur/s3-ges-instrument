#pragma once
#include "voice-ids.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    voice_id_t id;
    unsigned level;
    unsigned angle_period_ms; // Zero selects the speed/RPM timer.
} alert_t;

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
    out.angle_period_ms=10u*(unsigned)(90.f/(1.f+3.f*x+6.f*x*x)+.5f);
    float step=car?5:10;
    if(excess>=2*step) out.level=3;
    else if(excess>=step) out.level=2;
    if(r>p && (car || fabsf(pitch)<75 || p<=0)) out.id=car?VOICE_TILT:VOICE_BANK;
    else if(car) out.id=p>=10?VOICE_PITCH:(pitch>0?VOICE_UPHILL:VOICE_DOWNHILL);
    else out.id=pitch>0?VOICE_NOSE:VOICE_PULL;
    return out;
}

static inline alert_t drive_alert(float kmh,float rpm,int speed_limit,int rpm_limit,bool tach)
{
    unsigned speed=0,rev=0;
    if(speed_limit && isfinite(kmh) && kmh>=speed_limit)
        speed=kmh>=speed_limit+20?3:kmh>=speed_limit+10?2:1;
    if(rpm_limit && isfinite(rpm) && rpm>=rpm_limit)
        rev=rpm>=rpm_limit+1000?3:rpm>=rpm_limit+500?2:1;
    alert_t out={VOICE_NONE,0,0};
    if(rev>speed || (rev && rev==speed && tach)){
        out.id=VOICE_RPM;
        out.level=rev;
    } else if(speed){
        out.id=VOICE_SPEED;
        out.level=speed;
    }
    return out;
}

static inline unsigned alert_period(alert_t a,unsigned elapsed_ms)
{
    if(a.angle_period_ms) return a.angle_period_ms;
    unsigned level=a.level;
    // Begin with spaced pulses, then tighten the spacing if the condition persists.
    const unsigned interval[]={0,850,500,280,145};
    if(level<3 && elapsed_ms>=3000) ++level;
    if(level<3 && elapsed_ms>=6500) ++level;
    return interval[level];
}

static inline unsigned pulse_duration(unsigned period_ms)
{
    return period_ms>=160 ? 80 : 10*((period_ms+10)/20);
}
