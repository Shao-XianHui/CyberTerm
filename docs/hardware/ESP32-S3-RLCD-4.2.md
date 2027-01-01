# ESP32-S3-RLCD-4.2

> **V3.0 开发状态**　GPIO1/2、R7 装配及启动状态待核。外接 GPIO 输入与输出、UART 收与发、I²C 快照均未批准。`ls /dev` 只列现有节点。见[分板审查与复原要求](../V3.0/V3.0-M4-第四阶段评审记录.md)。

## 基本信息与修订
2026-12-28 查阅。CT 黑白非触摸参考板。本轮未复核实物 PCB 丝印及修订号。

## CPU 与存储
厂商标称 ESP32-S3-WROOM-1-N16R8，最高 240 MHz，512 KiB SRAM、8 MiB PSRAM、16 MiB Flash。

## 引脚与冲突
GPIO 编号。SPI 时钟 11、数据 12、片选 40、DC 5、复位 41。I²C 数据 13、时钟 14 由多个外设共享。BOOT 0、KEY 18。通用引脚表含 TP 字样，不能据此认定装有触控。

## 显示控制器、像素与刷新
ST7305。CT [驱动](../../CyberTerm/firmware/CyberTerm/ST7305_U8g2.cpp) 使用 24 MHz SPI、38×50 个 8×8 tile，1 bit 黑白，300×400 转 400×300。历史 top 实拍确认时钟和数据更新，底边未完全覆盖。

## 输入与触控
CT 使用 BLE HID、USB CDC 和板载 KEY，无触控。

## 通信
2.4 GHz Wi-Fi、BLE、USB D−/D+ 19/20。Host 限制见[索引](README.md)。

## RTC、音频、温湿度与 SD
PCF85063 系列、[SHTC3](https://files.waveshare.com/wiki/common/SHTC3_Datasheet.pdf)、ES8311。I²S MCLK/BCLK/LRCK/输出/输入依次 16/9/45/8/10，功放 46。SDMMC 单线 CLK/CMD/D0 38/21/39。

厂商 05_I2C_SHTC3 的 port_bsp/i2c_equipment.cpp 额外减去 SHTC3_PETP_VOL（头文件取 4）。本版 /dev/temperature 使用传感器数据手册换算，不预设板级温差补偿。校准前数值代表传感器测量值，不能当作已校准室温。共享总线复用 Sound.h 所用 Wire 配置，需实测音效与读取并发。

## 电源
电池电压 ADC 4，R21/R23 为 200 kΩ/100 kΩ，软件按三倍换算。RTC 后备电源单独核对，整机待机电流未测。

## 分区与烧录恢复
[V2.6](../V2.6详细设计.md) 起使用 `ct_16m_ota4m_v1`，普通升级须核实统一分区表和 `app0` 启动选择，目标为 `0x10000`、4 MiB。旧版 3 MiB `app0` 地址相同，不能仅凭地址判断。详见[贡献指南](../../CONTRIBUTING.md)。

## SDK、依赖与示例
CT 使用 Arduino ESP32 3.3.12。对照厂商 05_I2C_SHTC3 和 10_U8G2_Test。第一方 Apache-2.0，第三方库和字体分别核对。

## CT 适配与验证状态
自 V2.1 起使用 `-Board Mono`，与三色板共享应用，保留首次教程和 ST7305 局刷。V2.1 正式版与当前 V2.2 源码均已由维护者确认实机验证通过（见 [V2.1 验收报告](../V2.1.md) 与 [V2.2 详细设计](../V2.2详细设计.md)）。

## 来源
[厂商规格](https://docs.waveshare.com/ESP32-S3-RLCD-4.2)、[原理图](https://files.waveshare.com/wiki/ESP32-S3-RLCD-4.2/ESP32-S3-RLCD-4.2-schematic.pdf)、[厂商仓库](https://gitee.com/waveshare/ESP32-S3-RLCD-4.2)，本机检出 f7ba4c49773d4a285491916a797783b82cb8ef6f。
