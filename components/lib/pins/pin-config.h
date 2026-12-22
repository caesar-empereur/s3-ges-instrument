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

// Route UART2 through the GPIO matrix to the board RX/TX pads.
// GPIO19/20 remain dedicated to native USB Serial/JTAG.
#define PIN_UART2_RX 44
#define PIN_UART2_TX 43
#define PIN_GPS_UART_BAUD 9600
