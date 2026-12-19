#pragma once
#include "gpsdata.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// P4 NMEA 0183 receiver. Parse each complete sentence before consuming the
// next one so GPS and BeiDou GSVs in the same UART burst cannot overwrite.
class Nmea {
    gps_data_t data{};
    uint32_t rmc=0, gga=0, gp=0, bd=0, speed=0, course=0;
    char epoch[32]{};
    static bool number(const char *field, double &v) {
        char *end;
        v=strtod(field,&end);
        return end!=field && !*end && std::isfinite(v);
    }
    static int satellites(const char *field) {
        double v;
        return number(field,v) && v>=0 && v<=999 ? int(v) : 0;
    }
    static bool coordinate(const char *field,const char *hem,bool lat,float &out) {
        double v;
        if(!hem[0] || hem[1] || !strchr(lat?"NS":"EW",*hem) ||
           !number(field,v) || v<0 || v>18000) return false;
        int deg=int(v/100);
        double minutes=v-deg*100;
        if(minutes>=60 || deg+minutes/60>(lat?90:180)) return false;
        out=float(deg+minutes/60)*((*hem=='S'||*hem=='W')?-1:1);
        return true;
    }
    void local_time(const char *time,const char *date) {
        data.utc_time[0]=0;
        if(strspn(time,"0123456789")!=6 || strspn(date,"0123456789")!=6 || date[6]) return;
        if(time[6] && (time[6]!='.' || !time[7] || time[7+strspn(time+7,"0123456789")])) return;
        // GPS NMEA time is UTC. Convert it to China Standard Time (UTC+8).
        int hour = (time[0] - '0') * 10 + (time[1] - '0');
        int minute = (time[2] - '0') * 10 + (time[3] - '0');
        int second = (time[4] - '0') * 10 + (time[5] - '0');
        int year = 2000 + (date[4] - '0') * 10 + (date[5] - '0');
        int month = (date[2] - '0') * 10 + (date[3] - '0');
        int day = (date[0] - '0') * 10 + (date[1] - '0');
        static const int month_lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
        const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        if(month < 1 || month > 12 || day < 1 ||
           day > month_lengths[month - 1] + (month == 2 && leap ? 1 : 0) ||
           year < 2000 || year > 2099 || hour < 0 || hour > 23 ||
           minute < 0 || minute > 59 || second < 0 || second > 59) return;
        if (hour >= 16) {
          const int month_days=month_lengths[month-1]+(month==2 && leap);
          if (++day > month_days) {
            day = 1;
            if (++month > 12) {
              month = 1;
              ++year;
            }
          }
        }
        hour = (hour + 8) % 24;
        char formatted[32];
        int length=snprintf(formatted, sizeof(formatted), "%04d-%02d-%02d %02d:%02d:%02d",
                 year, month, day, hour, minute, second);
        if(length==19) memcpy(data.utc_time,formatted,20);
    }
    void set_speed(double knots,uint32_t now) {
        data.speed_valid=knots>=0 && knots<=1000;
        if(!data.speed_valid) return;
        data.speed_mps=float(knots*0.514444444);
        data.speed=int16_t(lround(knots*1.852));
        data.speed_kont=int16_t(lround(knots));
        speed=now;
    }
    void set_course(double degrees,uint32_t now) {
        data.heading_valid=degrees>=0 && degrees<=360;
        if(!data.heading_valid) return;
        data.course_deg=degrees==360 ? 0 : float(degrees);
        data.heading=int16_t(lround(degrees)%360);
        course=now;
    }
public:
    int used=0;
    char status=0;
    // Mutates a complete, null-terminated sentence, never the diagnostic copy.
    bool parse(char *line,uint32_t now) {
        char *star=strchr(line,'*');
        if(*line!='$' || !star || star-line<6 || strlen(star+1)!=2 ||
           strspn(star+1,"0123456789ABCDEFabcdef")!=2) return false;
        unsigned char sum=0;
        for(char *c=line+1;c<star;c++) sum^=*c;
        if(sum!=strtoul(star+1,nullptr,16) || line[6]!=',') return false;
        *star=0;
        const char *f[20]={line};
        int n=1;
        for(char *c=line;*c && n<20;c++){
            if(*c==','){ *c=0; f[n++]=c+1; }
        }
        const char *type=line+3;
        double v=0;
        if(!strcmp(type,"RMC") && n>=10) {
            status=f[2][0];
            local_time(f[1],f[9]);
            char key[32];
            snprintf(key,sizeof key,"%.6s/%.16s",f[9],f[1]);
            if(data.utc_time[0] && strcmp(epoch,key)){
                strcpy(epoch,key);
                data.fix_updated_ms=rmc=now;
            }
            data.fix_valid=status=='A' && data.utc_time[0] &&
                coordinate(f[3],f[4],true,data.latitude) &&
                coordinate(f[5],f[6],false,data.longitude);
            set_speed(number(f[7],v)?v:-1,now);
            set_course(number(f[8],v)?v:-1,now);
        } else if(!strcmp(type,"GGA") && n>=11) {
            used=satellites(f[7]);
            gga=now;
            data.altitude_valid=satellites(f[6])>0 && !strcmp(f[10],"M") &&
                number(f[9],v) && v>=-1000 && v<=30000;
            if(data.altitude_valid){
                data.altitude_m=float(v);
                data.altitude=int16_t(lround(v));
                data.altitude_feet=int16_t(fmin(32767,lround(v*3.28084)));
            }
        } else if(!strcmp(type,"GSV") && n>=4) {
            if(!strncmp(line,"$GP",3)){ data.gps_sat_num=satellites(f[3]); gp=now; }
            if(!strncmp(line,"$BD",3)||!strncmp(line,"$GB",3)){
                data.beidou_sat_num=satellites(f[3]); bd=now;
            }
        } else if(!strcmp(type,"VTG") && n>=9) {
            if(n>9 && *f[9]=='N') return true;
            if(number(f[7],v) && !strcmp(f[8],"K")) set_speed(v/1.852,now);
            else if(number(f[5],v) && !strcmp(f[6],"N")) set_speed(v,now);
            if(number(f[1],v) && !strcmp(f[2],"T")) set_course(v,now);
        } else return false;
        return true;
    }
    gps_data_t read(uint32_t now) const {
        auto out=data;
        out.fix_valid &= now-rmc<=2500;
        out.speed_valid &= out.fix_valid && now-speed<=2500;
        out.heading_valid &= out.fix_valid && now-course<=2500;
        out.velocity_valid=out.speed_valid && out.heading_valid;
        out.altitude_valid &= out.fix_valid && now-gga<=2500;
        if(now-rmc>2500) out.utc_time[0]=0;
        if(now-gp>12000) out.gps_sat_num=0;
        if(now-bd>12000) out.beidou_sat_num=0;
        return out;
    }
    int used_count(uint32_t now) const {return now-gga<=2500 ? used : 0;}
};
