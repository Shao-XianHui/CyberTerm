/**
 * CyberTerm Web Flash — Verified ESP32-S3 hardware registers, board profiles, and protocol constants.
 *
 * All register addresses, bitmasks, and reset constants are verified against:
 * - ESP-IDF v5.4.1 (soc/esp32s3/register/soc/rtc_cntl_reg.h, hal/esp32s3/include/hal/rwdt_ll.h,
 *   soc/esp32s3/include/soc/boot_mode.h, esp_rom/esp32s3/esp_rom_caps.h)
 * - Phase B real-hardware verification (B-02a, B-02b-1, B-02b-2, B-02b-3a, B-02b-3b).
 */

export const ESPRESSIF_VID = 0x303a;
export const ESP32S3_SHARED_PID = 0x1001;
export const ESP32S3_CHIP_ID = 9;

export const ROM_BAUDRATE = 115200;
export const TOUCH_1200_BAUDRATE = 1200;

/**
 * ESP32-S3 ROM UARTDEV_BUF_NO channel IDs (ESP-IDF v5.4.1 esp_rom_caps.h & B-02a/B-02b-2 real hardware).
 * Note: upstream esptool-js@0.8.0/0.8.3 wrongly sets UARTDEV_BUF_NO_USB = 3 for USB-Serial/JTAG.
 */
export const ROM_BUF_NO = Object.freeze({
  UART0: 0,
  UART1: 1,
  USB_OTG: 3,
  USB_SERIAL_JTAG: 4,
});

export const ESP32S3_REGS = Object.freeze({
  GPIO_STRAP_REG: 0x60004038,
  GPIO_STRAP_SPI_BOOT_MASK: 1 << 3, // bit 3 = GPIO0 (1 = SPI_FAST_FLASH_BOOT, 0 = Download)

  RTC_CNTL_OPTION1_REG: 0x6000812c,
  RTC_CNTL_FORCE_DOWNLOAD_BOOT_MASK: 0x00000001, // bit 0

  RTC_CNTL_WDTCONFIG0_REG: 0x60008098,
  RTC_CNTL_WDTCONFIG1_REG: 0x6000809c,
  RTC_CNTL_WDTFEED_REG: 0x600080ac,
  RTC_CNTL_WDTWPROTECT_REG: 0x600080b0,
  RWDT_WKEY: 0x50d83aa1,

  RTC_CNTL_SWD_CONF_REG: 0x600080b4,
  RTC_CNTL_SWD_WPROTECT_REG: 0x600080b8,
  SWD_WKEY: 0x8f1d312a,
  SWD_AUTO_FEED_EN_MASK: 0x80000000, // bit 31

  UARTDEV_BUF_NO: 0x3fcef14c,
});

/**
 * Verified RWDT whole-chip reset constants (ESP-IDF v5.4.1 rwdt_ll.h + B-02b-3b-2 real hardware).
 * WDT_EN(31)=1 | STG0(30:28)=4(RWDT_LL_STG_SEL_RESET_RTC) | CPU_RST_LEN(18:16)=1 |
 * SYS_RST_LEN(15:13)=1 | CHIP_RESET_EN(8)=1 | CHIP_RESET_WIDTH(7:0)=20(0x14).
 */
export const RWDT_RESET_PARAMS = Object.freeze({
  STG0_HOLD_TICKS: 2000,
  CONFIG0_VALUE: 0xc0012114,
  FEED_VALUE: 0x80000000,
});

/**
 * Independent hardware profiles strictly scoped to the 2 supported CyberTerm ESP32-S3 boards.
 */
export const BOARD_PROFILES = Object.freeze({
  "rlcd42-mono": Object.freeze({
    id: "rlcd42-mono",
    ctfwBoardName: "Mono",
    displayName: "Waveshare ESP32-S3-RLCD-4.2 (黑白屏)",
    chipId: ESP32S3_CHIP_ID,
    appOffset: 0x10000,
    appMaxSize: 3 * 1024 * 1024,
    unifiedAppMaxSize: 4 * 1024 * 1024,
    slotLabel: "app0",
    slotSize: 3 * 1024 * 1024,
    unifiedSlotSize: 4 * 1024 * 1024,
    partitionOffset: 0x8000,
    partitionSize: 0xc00,
    expectedPartitionSha256:
      "ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9",
    unifiedPartitionSha256:
      "fa6af7e15a821c0a02e7652837367638dce3574475e03b625c08ab6014457600",
    flashSize: "16MB",
    verifiedOnHardware: true,
  }),
  "rlcd42-tricolor": Object.freeze({
    id: "rlcd42-tricolor",
    ctfwBoardName: "4.2C",
    displayName: "Waveshare ESP32-S3-Touch-RLCD-4.2C (三色屏)",
    chipId: ESP32S3_CHIP_ID,
    appOffset: 0x10000,
    appMaxSize: 3 * 1024 * 1024, // 3 MiB compile-time cap enforced on legacy <= V2.5
    unifiedAppMaxSize: 4 * 1024 * 1024,
    slotLabel: "factory",
    slotSize: 8 * 1024 * 1024, // Verified 8 MiB factory partition on legacy Waveshare 4.2C
    unifiedSlotSize: 4 * 1024 * 1024,
    partitionOffset: 0x8000,
    partitionSize: 0xc00,
    expectedPartitionSha256:
      "4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9",
    unifiedPartitionSha256:
      "fa6af7e15a821c0a02e7652837367638dce3574475e03b625c08ab6014457600",
    expectedBootloaderSha256:
      "8d43366a78d2b1dda31a27dd18c7b59af95e40520006ff3a12460bcdd031100c",
    flashSize: "16MB",
    verifiedOnHardware: false,
  }),
});

export const ENGINEERING_TIMINGS = Object.freeze({
  touch1200HoldMs: 120,
  touch1200DisconnectTimeoutMs: 1500,
  romReenumWaitMs: 2500,
  rtsPulseMs: 100,
  rtsDisconnectTimeoutMs: 1500,
  rwdtDisconnectTimeoutMs: 2000,
  reconnectDebounceMs: 450,
  appReconnectTimeoutMs: 8000,
});
