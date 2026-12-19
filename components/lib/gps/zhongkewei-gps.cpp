#include "zhongkewei-gps.h"
#include "nmea.h"
#include "gps-link-diag.h"
#include "../pins/pin-config.h"
#include <Arduino.h>
#include "driver/gpio.h"
#include "driver/uart.h"

static constexpr uart_port_t port=UART_NUM_2;
static constexpr uint32_t rates[]={PIN_GPS_UART_BAUD,115200,38400,57600,19200,4800,230400};
static unsigned rate_index;
static bool ready, locked;
static uint32_t rate_since, last_nmea;
static Nmea receiver;
static char sentence[160];
static size_t length;

#define GPS_DIAG_LINE_COUNT 12
#define GPS_DIAG_LINE_LEN 96
static char gpsDiagLines[GPS_DIAG_LINE_COUNT][GPS_DIAG_LINE_LEN];
static uint32_t gpsDiagLineHead = 0;   // 下一行写入的位置
static uint32_t gpsDiagLineCount = 0;  // 环形缓冲里有效的行数
static char gpsDiagCurrent[GPS_DIAG_LINE_LEN];
static uint32_t gpsDiagCurrentLen = 0;
static uint32_t gpsDiagRxBytes = 0;
static uint32_t gpsDiagRxLines = 0;
static uint32_t gpsDiagNmeaLines = 0;
static uint32_t gpsDiagLastRxMs = 0;


static void gpsDiagCommitLine()
{
  if (gpsDiagCurrentLen == 0) return;
  gpsDiagCurrent[gpsDiagCurrentLen] = '\0';
  memcpy(gpsDiagLines[gpsDiagLineHead], gpsDiagCurrent, gpsDiagCurrentLen + 1);
  gpsDiagLineHead = (gpsDiagLineHead + 1) % GPS_DIAG_LINE_COUNT;
  if (gpsDiagLineCount < GPS_DIAG_LINE_COUNT) gpsDiagLineCount++;
  gpsDiagRxLines++;
  gpsDiagCurrentLen = 0;
}

static void gpsDiagPushChar(char c)
{
  gpsDiagRxBytes++;
  gpsDiagLastRxMs = millis();
  if (c == '\r') return;
  if (c == '\n')
  {
    gpsDiagCommitLine();
    return;
  }
  unsigned char uc = static_cast<unsigned char>(c);
  gpsDiagCurrent[gpsDiagCurrentLen++] = (uc >= 0x20 && uc < 0x7F) ? c : '.';
  // 太长（多半是波特率不对、一直没有换行）就先截断成一行，避免看不到任何内容。
  if (gpsDiagCurrentLen >= GPS_DIAG_LINE_LEN - 1) gpsDiagCommitLine();
}


void gps_start(){
    uart_config_t cfg={};
    cfg.baud_rate=rates[0];
    cfg.data_bits=UART_DATA_8_BITS;
    cfg.parity=UART_PARITY_DISABLE;
    cfg.stop_bits=UART_STOP_BITS_1;
    cfg.flow_ctrl=UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk=UART_SCLK_DEFAULT;
    // Both pins normally belong to USB Serial/JTAG. The ROM download
    // mode still owns them at reset; only the application uses UART2.
    gpio_reset_pin((gpio_num_t)PIN_UART2_RX);
    gpio_reset_pin((gpio_num_t)PIN_UART2_TX);
    gpio_pullup_dis((gpio_num_t)PIN_UART2_TX);
    if(uart_param_config(port,&cfg)!=ESP_OK ||
       uart_set_pin(port,UART_PIN_NO_CHANGE,PIN_UART2_RX,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE)!=ESP_OK ||
       uart_driver_install(port,4096,0,0,nullptr,0)!=ESP_OK) {
        ESP_LOGE("GPS","UART2 init failed");
        return;
    }
    ready=true;
    rate_since=millis();
}

// Called from the UI thread, including during transitions. Bound work per
// pass and let the hardware driver buffer bytes during a slow map redraw.
void gps_poll(){
    if(!ready) return;
    uint32_t now=millis();
    uint8_t buf[512];
    int n=uart_read_bytes(port,buf,sizeof buf,0);
    for(int i=0;i<n;i++){
        char c=buf[i];
        gpsDiagPushChar(c);
        if(c=='$') length=0;
        if(c=='\r'||c=='\n'){
            sentence[length]=0;
            if(length && receiver.parse(sentence,now)){
                ++gpsDiagNmeaLines;
                last_nmea=now;
                // Leave USB D+ undriven until a real GPS is detected.
                if(!locked && uart_set_pin(port,PIN_UART2_TX,UART_PIN_NO_CHANGE,
                                           UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE)!=ESP_OK)
                    ESP_LOGW("GPS","TX unavailable, receive only");
                locked=true;
            }
            length=0;
        }else if(c>=32 && c<127 && length<sizeof sentence-1 && (length || c=='$')){
            sentence[length++]=c;
        }else length=0;
    }
    if(locked && now-last_nmea>5500){
        locked=false;
        rate_since=now;
        receiver=Nmea{};
    }
    if(!locked && now-rate_since>=2400){
        unsigned next=(rate_index+1)%(sizeof rates/sizeof rates[0]);
        if(uart_set_baudrate(port,rates[next])==ESP_OK) rate_index=next;
        uart_flush_input(port);
        length=gpsDiagCurrentLen=gpsDiagLineCount=gpsDiagLineHead=0;
        rate_since=now;
    }
}

gps_data_t get_gps_data(){return receiver.read(millis());}

extern "C" void gps_link_get_status(gps_link_status_t *s){
    if(!s) return;
    uint32_t now=millis();
    auto data=receiver.read(now);
    *s={};
    s->ready=ready;
    s->locked=locked && now-last_nmea<=2500;
    s->baud=rates[rate_index];
    s->rx_pin=PIN_UART2_RX;
    s->tx_pin=PIN_UART2_TX;
    s->rx_bytes=gpsDiagRxBytes;
    s->rx_lines=gpsDiagRxLines;
    s->nmea_lines=gpsDiagNmeaLines;
    s->last_rx_ms=gpsDiagLastRxMs;
    s->idle_ms=gpsDiagRxBytes ? now-gpsDiagLastRxMs : 0;
    s->fix_valid=data.fix_valid;
    s->rmc_status=receiver.status;
    s->used_sat=receiver.used_count(now);
    s->gps_vis_sat=data.gps_sat_num;
    s->beidou_vis_sat=data.beidou_sat_num;
    s->latitude=data.latitude;
    s->longitude=data.longitude;
}

extern "C" size_t gps_link_get_recent_lines(char * out, size_t size, uint32_t max_lines)
{
  if (out == NULL || size == 0) return 0;
  out[0] = '\0';
  uint32_t count = gpsDiagLineCount < max_lines ? gpsDiagLineCount : max_lines;
  size_t used = 0;
  for (uint32_t i = 0; i < count; i++)
  {
    uint32_t index = (gpsDiagLineHead + GPS_DIAG_LINE_COUNT - count + i) % GPS_DIAG_LINE_COUNT;
    int written = snprintf(out + used, size - used, "%s%s", i == 0 ? "" : "\n", gpsDiagLines[index]);
    if (written < 0) break;
    if ((size_t)written >= size - used)
    {
      used = size - 1;
      break;
    }
    used += (size_t)written;
  }
  return used;
}
