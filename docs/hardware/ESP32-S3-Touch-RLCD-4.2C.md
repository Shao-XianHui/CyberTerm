# ESP32-S3-Touch-RLCD-4.2C

> **V3.0 开发状态**　GPIO1/2/3 的 SD 标注冲突、R7 装配及触控占址待核。外接 GPIO 输入与输出、UART 收与发、I²C 快照均未批准。`ls /dev` 只列现有节点。见[分板审查与复原要求](../V3.0/V3.0-M4-第四阶段评审记录.md)。

## 基本信息与修订
2026-12-28 查阅。原理图标题省略 C 后缀，按产品仓库区分。维护者报告已收板且原厂触控可用。本轮未复核实物 PCB 丝印及修订号。

## CPU 与存储
厂商标称 ESP32-S3-WROOM-1-N16R8，最高 240 MHz，512 KiB SRAM、8 MiB PSRAM、16 MiB Flash。

## 引脚与冲突
GPIO 编号。SPI 时钟 11、数据 12、片选 40、DC 5、复位 41。I²C 数据 13、时钟 14 由多个外设共享。BOOT 0、KEY 18。原理图有 TP_RESET、TP_INT，board_config 两个宏均为 GPIO_NUM_NC，不套用其他板引脚。

## 显示控制器、像素与刷新
ST7306 横屏 400×300。esp_lcd_st7306.c 中横向每 2×2 像素一字节，索引 (x/2)×150+y/2（整除），整屏 30000 B。纯黑 FF、红 CC、白 33。全帧 flush 调用 draw_bitmap，局刷与残影待测。

## 输入与触控
V3.0 原候选冻结后，开发分支按维护者要求增加菜单触控，仅 4.2C 启用。旧候选和此前写入的红色开机图标版本均不含此功能。

- **单指点按**　按下和松开落在同一可见菜单项内，选中并执行一次。首页、设置、更多、电源、语言、无线、蓝牙、网络列表、连接目录、会话、SD 目录和备份列表按实际显示的图标或菜单行命中。空白处无动作。
- **水平滑动**　水平移动至少 72 像素，纵向偏移不超过 32 像素，700 ms 内松开。[分页首页](../独立联网终端.md#首页应用与-vi-翻页)左滑下一页、右滑上一页，滑动不打开应用。子菜单右滑返回一级，目录内优先回到父目录。从首页直接打开电源页时返回首页，从更多设置打开时返回更多。短点按限 400 ms 和每轴 12 像素。多指、长按、跨行拖动、按键打断均不触发点按。
- **边界**　触控只用于首页翻页、菜单点按和相关页面的返回。实时 TTY、SSH、本地 Shell、教程、命令输入、编辑、密码、锁屏、待机及确认页仍按原有方式操作。触控不模拟打字或确认，不向会话发送字节。进入终端后仍用原有键盘操作。
- **DSL 影响分析**　复用菜单选择和返回逻辑，保留来源、权限、状态反馈、确认及保存规则。主名、别名、前缀、脚本和输出不变。Shell 的 `touch` 仍用于创建文件或连接草稿。
- **实现**　[菜单触控](../../CyberTerm/firmware/CyberTerm/MenuTouch.h)通过 SharedWire 访问 CST836U（0x15），按[厂商驱动](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/blob/da661b23573c5e8ba7391aaf15f2f360e30dc11e/examples/arduino/libraries/esp_lcd_touch_cst836u/src/esp_lcd_touch_cst836u.c)解析单指事件。横屏不交换坐标轴，不镜像，沿用[厂商 BSP](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/blob/da661b23573c5e8ba7391aaf15f2f360e30dc11e/examples/arduino/libraries/board_config/src/esp32_s3_touch_rlcd_4_2c.c)左下角补偿。总线忙或读取失败取消手势，延迟重试，不重置总线。
- **实机复测要点**（[V3.0 整体验收](../V3.0/V3.0-M6-候选与综合验收记录.md)已通过）　核对四角和左下区域、短点与滑动、设置逐级返回、键盘交替、低电量、锁屏及长时间无操作后首次触摸。检查与音频和温湿度访问共存、总线错误恢复。Mono 回归原键盘路径。

## 通信
2.4 GHz Wi-Fi、BLE、USB D−/D+ 19/20。Host 限制见[索引](README.md)。

## RTC、音频、温湿度与 SD
PCF85063 系列、[SHTC3](https://files.waveshare.com/wiki/common/SHTC3_Datasheet.pdf)、ES8311。I²S MCLK/BCLK/LRCK/输出/输入依次 16/9/45/8/10，功放 46。SDMMC 单线 CLK/CMD/D0 38/21/39。

原理图总表把 MOSI/SCK/MISO 标成 GPIO1/2/3，SD1 卡座详图和同版[厂商 BSP](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/blob/da661b23573c5e8ba7391aaf15f2f360e30dc11e/examples/arduino/libraries/board_config/src/bsp/esp32_s3_touch_rlcd_4_2c.h)均为 GPIO21/38/39。采用后者，R7 未装，单线模式不驱动 GPIO17。首次实测先核对板号及只读挂载。

## 电源
电池电压 ADC 4，R21/R23 为 200 kΩ/100 kΩ，复用黑白板三倍换算，实物精度待测。RTC 后备电源单独核对，整机待机电流未测。

## 分区与烧录恢复
[V2.6](../V2.6详细设计.md) 起与 Mono 共用 `ct_16m_ota4m_v1`。普通升级须核实统一分区表与 `app0` 启动选择，只用 4.2C 专用应用（`0x10000`，4 MiB）。原厂 8 MiB `factory` 仅适用旧布局，不可直接写入 V2.6+ 应用。厂商 FactoryOnly 整包与 CT 应用不可互换。

**V2.1 单机核验，2026-12-29。** 维护者指认并单独授权的这块 4.2C，USB 身份与既往直连记录一致。实读为 ESP32-S3 v0.2、16 MiB Flash，安全启动与 Flash 加密均关闭。原厂引导和分区与已有校验通过的原机恢复副本匹配。3072 B 分区表 SHA-256 为 `4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9`，与[厂商布局](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/blob/da661b23573c5e8ba7391aaf15f2f360e30dc11e/examples/factory/partitions.csv)一致。NVS 位于 0x9000，大小 0x6000，phy_init 位于 0xf000。唯一应用为 0x10000 的 8 MiB factory，后接 storage 和 model。

本次授权只覆盖这台已核对身份的样机和 `9931ec6` 的 4.2C 候选。按维护者要求不另做固件备份。独立核对镜像目标、提交、摘要、容量、真实分区和启动布局后只写应用，复核写入区摘要。禁止写入编译生成的引导、OTA 数据、分区表或合并包。本机纳入双板开发环境。其他设备须独立核验和授权。

## SDK、依赖与示例
厂商 Arduino ESP32 3.3.12、ESP-IDF 6.0.2，01_lvgl 用 LVGL 9.5.0，仅供对照。第一方 Apache-2.0，第三方库和字体分别核对。

## CT 适配、实验与待验证项
V2.0 开发分支从 V1.9.7 的 `d104dab` 移植。保留 400×300 横屏、顶部 12 px 状态栏、50×18 字格、BLE 键盘、KEY 和 TinyUSB CDC。未初始化 CST836U，未引入 LVGL。共享原来的本地命令、文件系统、Wi-Fi、SSH 与外设服务。

首次检出按[工具说明](../../CyberTerm/tools/README.md)初始化。两个目标共用 ESP32 Arduino 3.3.12 和 U8g2 依赖。三色板按厂商配置选择 16 MiB Flash、OPI PSRAM 和 `app3M_fat9M_16MB`，USB 沿用 CyberTerm 的 TinyUSB。3 MiB 仅用于编译和校验产物，实物分区见上节。

```powershell
.\cyberterm.ps1 Build -Board 4.2C -DefaultFeatures
.\cyberterm.ps1 Plan -Board 4.2C
.\cyberterm.ps1 Test
```

应用位于 `.cyberterm/build/CyberTerm-4.2C/CyberTerm.ino.bin`。不带板型的 Build 和 Plan 仍指向黑白板。自 V2.1 起与 Mono 成对发布，三色板使用独立登记的 `FlashDirect -Board 4.2C`，须匹配上述原厂引导和分区。X5 仍仅绑定 Mono。

### DSL 影响分析（DSL Impact）

板型由开发者在构建时指定。核对 Modules.h 后沿用 `:version` / `version` 和 `cat /proc/version` 查询 `V2.2-4.2C`（已归档的 V2.1 正式镜像为 `V2.1-4.2C`，V2.0 原为 `V2.0-dev-ST7306`）。版本字符串及引用它的输出随目标变化。无运行时换板操作，无需为板型增加命令或持久化配置。

### 显示和验收

- [驱动](../../CyberTerm/firmware/CyberTerm/ST7306.cpp)按厂商初始化序列和 40 MHz SPI 模式 0 工作。保留 U8g2 R1 单色画布，另用 15,200 B PSRAM 标记红色区域。R1 的纵向倒序已包含厂商 BSP 的 Y 镜像。每次有变化时通过一次 RAMWR 顺序发送 50 段各 600 B，未启用面板局刷。
- 红色用于选中条左缘、确认页顶栏、低电量和终端光标。终端保留 ANSI 红色、亮红色、256 色纯红阶和偏红 RGB 的前景或背景，其他颜色沿用黑白映射。保留反白、文字与回滚。红色不承担唯一提示。
- V3.0 开发提交 `d19c6e1` 起，[开机画面](../../CyberTerm/firmware/CyberTerm/Display.h)在黑底上显示全红 `>_`。箭头高 13 像素，光标 10×2 像素，字标下方红线 118×1 像素。保持 3 秒展示时长，Mono 沿用原图。纯视觉调整不改变 DSL、输入或配置。实机核对两段红色笔画的对比度、横线连续性及进入首页或解锁页后是否有残留。旧开发版 `f392afa` 的箭头为白色，原候选 `514e67b` 无红色点缀。
- [离线回归](../../CyberTerm/tests/st7306_test.cpp)按厂商四像素掩码对照整帧，覆盖三种纯色、四角、非对齐色块、宽字符和回滚。此测试不测 SPI 电气时序。
- V2.1 正式版与当前 V2.2 源码均已在该样机完成应用写入与摘要校验，维护者确认双板键盘版实机验证通过。详见 [V2.1 验收报告](../V2.1.md) 与 [V2.2 详细设计](../V2.2详细设计.md)。

## 来源
[厂商规格](https://docs.waveshare.com/ESP32-S3-Touch-RLCD-4.2C)、[原理图](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/blob/da661b23573c5e8ba7391aaf15f2f360e30dc11e/hardware/schematic/ESP32-S3-Touch-RLCD-4.2.pdf)、[代码 da661b2](https://github.com/waveshareteam/ESP32-S3-Touch-RLCD-4.2C/tree/da661b23573c5e8ba7391aaf15f2f360e30dc11e/examples/arduino/libraries)。
