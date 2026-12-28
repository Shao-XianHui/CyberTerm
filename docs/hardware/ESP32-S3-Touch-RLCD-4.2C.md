# ESP32-S3-Touch-RLCD-4.2C

## 基本信息与修订
2026-12-28 查阅。原理图标题省略 C 后缀，按产品仓库区分。维护者报告已收板且原厂触控可用。本轮未复核实物 PCB 丝印及修订号。

## CPU 与存储
厂商标称 ESP32-S3-WROOM-1-N16R8，最高 240 MHz，512 KiB SRAM、8 MiB PSRAM、16 MiB Flash。

## 引脚与冲突
GPIO 编号。SPI 时钟 11、数据 12、片选 40、DC 5、复位 41。I²C 数据 13、时钟 14 由多个外设共享。BOOT 0、KEY 18。原理图有 TP_RESET、TP_INT，board_config 两个宏均为 GPIO_NUM_NC，不套用其他板引脚。

## 显示控制器、像素与刷新
ST7306 横屏 400×300。esp_lcd_st7306.c 中横向每 2×2 像素一字节，索引 (x/2)×150+y/2（整除），整屏 30000 B。纯黑 FF、红 CC、白 33。全帧 flush 调用 draw_bitmap，局刷与残影待测。

## 输入与触控
CST836U 经 I²C。esp_lcd_touch_cst836u.c 从 0x02 读点数，0x03 起每点取两组 12 位坐标，BSP 初始化交换与双镜像均关闭。旋转后四角与双指跟踪待测。

## 通信
2.4 GHz Wi-Fi、BLE、USB D−/D+ 19/20。Host 限制见[索引](README.md)。

## RTC、音频、温湿度与 SD
PCF85063 系列、[SHTC3](https://files.waveshare.com/wiki/common/SHTC3_Datasheet.pdf)、ES8311。I²S MCLK/BCLK/LRCK/输出/输入依次 16/9/45/8/10，功放 46。SDMMC 单线 CLK/CMD/D0 38/21/39。

## 电源
电池电压 ADC 4。RTC 后备电源单独核对，整机待机电流未测。

## 分区与烧录恢复
保留原厂镜像和实际分区。厂商 FactoryOnly 整包地址 0x0，禁止套用 CT 黑白 app 和烧录脚本。

## SDK、依赖与示例
厂商 Arduino ESP32 3.3.12、ESP-IDF 6.0.2，01_lvgl 用 LVGL 9.5.0，仅供对照。第一方 Apache-2.0，第三方库和字体分别核对。

## CT 适配、实验与待验证项
CT 未适配。先验证字形、第三色延迟、功耗、方向与触点。

## 来源
[厂商规格](https://docs.waveshare.com/ESP32-S3-Touch-RLCD-4.2C)、[原理图](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/blob/da661b23573c5e8ba7391aaf15f2f360e30dc11e/hardware/schematic/ESP32-S3-Touch-RLCD-4.2.pdf)、[代码 da661b2](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/tree/da661b23573c5e8ba7391aaf15f2f360e30dc11e/examples/arduino/libraries)。
