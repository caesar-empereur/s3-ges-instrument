#pragma once
#define PIN_SDMMC_CMD GPIO_NUM_1
#define PIN_SDMMC_CLK GPIO_NUM_2
#define PIN_SDMMC_D0 GPIO_NUM_3
#define PIN_SDMMC_D1 GPIO_NUM_NC
#define PIN_SDMMC_D2 GPIO_NUM_NC
#define PIN_SDMMC_D3 GPIO_NUM_NC

// Waveshare 2.16 schematic, KEYS: Key2 / Key3 sink to GND.
// T1 inverts Key1 (PWRON) onto SYS_OUT. All three are input-only.
#define PIN_BUTTON_BOOT GPIO_NUM_0
#define PIN_BUTTON_KEY GPIO_NUM_18
#define PIN_BUTTON_POWER GPIO_NUM_16

// UART2 shares the native USB D-/D+ pins. Disconnect GPS for USB download.
#define PIN_UART2_RX 19
#define PIN_UART2_TX 20
#define PIN_GPS_UART_BAUD 9600
