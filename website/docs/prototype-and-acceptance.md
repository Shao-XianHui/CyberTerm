# Website V0.1 原型核验与验收记录

> **当前发布判定**：**V0.1 候选构建（Candidate Build），尚未达到“正式 V0.1 可发布”门槛。**  
> 依据 `website/V0.1详细设计.md` §11：静态站点、本地依赖溯源、镜像与分区表校验逻辑、状态机 mock 测试与本地浏览器响应式检查已完成；**真机烧录与 NVS 保留验收（W05 / P01–P04）、真机应用确认与异常中断恢复实测（W07 / W08）以及生产 Ubuntu Nginx HTTPS 实测（W09）尚未执行**，均需取得用户明确授权后方可开展。本文档严格区分实测证据与模拟（mock）证据，不将未验证项标记为通过。

---

## 1. 测试环境与基线信息

| 项目 | 记录值 |
| --- | --- |
| 分支与基线 | `website` 分支（基于 `origin/website` `8a5f0be`） |
| 工作机系统 | Windows x64（PowerShell 7） |
| 自动化测试运行时 | Node.js `v26.12.1`（零 npm 运行时依赖，`node --test`） |
| 本地预览服务 | `python -m http.server 18080 --bind 127.0.0.1 -d website`（Python `3.12.4`） |
| 浏览器实测环境 | 内置 Chromium 桌面/移动视口审核（`http://localhost:18080/`） |
| 固定本地烧录库 | `esptool-js@0.8.0`（Apache-2.0），SHA-256 `63ad69922748e250fda9b1949609a96179c5bf6ede150988cfd5e6c3230bb852` |
| 校验覆盖的正式固件 | `build/CyberTerm-V0.5.bin` 至 `build/CyberTerm-V1.9.5.bin`（共 14 个黑白屏正式镜像，以 `CyberTerm-V1.9.5.bin` `8300eff81daf9b06d64dd2f53388fbf60d26b18a23721aebecea9e60770dcdc3` 为最新参考） |
| 目标分区表期望摘要 | `0x8000` 起 `3072 B`（`app3M_fat9M_16MB`），SHA-256 `ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9` |

---

## 2. 技术核验结论与已知约束（对应阶段 A–B）

1. **`esptool-js@0.8.0` 能力核验（源码核查）**：
   - 官方 npm 包内置完整独立 ESM 构建 `bundle.js`（`337,121 B`），导出 `ESPLoader`、`Transport` 等全部接口，运行时零外部依赖。
   - `writeFlash` 支持 `fileArray: [{ data: Uint8Array, address: 0x10000 }]`、`eraseAll: false`、`flashMode/Freq/Size: "keep"`、`compress: true`。
   - **进度回调口径**：在 `compress: true` 下，`reportProgress(fileIdx, written, total)` 报告的是**已发送到 stub 并确认的压缩分块字节数**，不代表持久写入或校验完成；页面已明确标注口径，并强制单调递增与节流刷新。
   - **SDM 限制**：`esptool-js` 在 Secure Download Mode 下会跳过 `SPI_FLASH_MD5`；本实现在进入写入前显式拒绝 `loader.secureDownloadMode === true` 与 `flashCryptCnt > 0`，并在 `writeFlash` 后独立调用 `loader.flashMd5sum(0x10000, padded.length)` 与本地 RFC 1321 MD5 比对（Layer B 证据）。
2. **镜像头与板型识别限制（源码与 14 个镜像实测）**：
   - 对仓库 `build/CyberTerm-V*.bin` 全部 14 个镜像核查显示，Arduino-ESP32 构建的 `esp_app_desc_t.project_name` 均为 `arduino-lib-builder`，无法单靠镜像头文字证明“黑白非触摸屏”。
   - **保守安全策略**：组合三重门槛——（1）本地结构/芯片 ID 9/XOR/内部 SHA-256/已审核黑白屏正式清单校验；（2）只读读取设备 `0x8000` 3072 字节分区表并与 `ace02503...` 比对；（3）用户写入前明确勾选确认实物板型。未登记本地开发镜像保守拒绝，提示改用 `.\cyberterm.ps1 FlashDirect`。
3. **Layer C 应用运行确认边界（源码核查）**：
   - 依据 `CyberTerm/firmware/CyberTerm/src/services/Console.cpp` 与 `CyberTerm/tools/ct.py`，设备默认启动后的 USB CDC 为 Local TTY 模式，主动忽略 `:version` 等命令（需在设备端长按 `KEY >= 3 s` 切入 PC API 模式），仅响应无副作用的 VT100 DSR 探针（`\x1b[5;1H\x1b[6n` → `\x1b[5;1R`）。
   - 此外，TinyUSB CDC 在复位后会触发 USB 重枚举，浏览器可能无法沿用旧 `SerialPort` 句柄自动重连。
   - **诚实降级策略**：本实现在复位后仅尝试只读 DSR 探针，绝不盲发命令或假造版本匹配；收到 DSR 响应时明确提示“固件已写入并完成设备端校验；设备已响应，目标版本待屏幕确认”（状态 `WrittenUnconfirmed`），未收到响应时提示“固件写入并校验成功，尚未自动确认设备启动”，引导用户观察微雪屏启动画面核对版本号与原 NVS 配置。

---

## 3. 资产体积与加载表现实测（W10）

| 文件 | 类别 | 实测字节数 | 加载时机 |
| --- | --- | ---: | --- |
| `website/index.html` | HTML | `10,541 B` | 初始加载 |
| `website/css/site.css` | CSS | `10,345 B` | 初始加载 |
| `website/js/main.js` | 自有 JS | `7,578 B` | 初始加载 |
| `website/js/flasher.js` | 自有 JS | `30,558 B` | 初始加载 |
| `website/js/firmware.js` | 自有 JS | `14,483 B` | 初始加载 |
| 图片 / 字体 / 第三方脚本 | 无 | `0 B` | 无 |
| **初始加载合计** | **HTML + CSS + 自有 JS** | **`73,505 B`（`71.78 KiB`）** | **首次打开页面** |
| `website/vendor/esptool-js/bundle.js` | 本地烧录库 | `337,121 B`（`329.22 KiB`） | **仅用户确认开始烧录时按需动态 `import()`** |
| `website/vendor/esptool-js/LICENSE` | 许可证文本 | `11,365 B` | 随发布包保留，运行时不请求 |

浏览器 Network 实测（`http://localhost:18080/`）：初始加载共发起 **5 个同源请求**（`/`、`css/site.css`、`js/main.js`、`js/firmware.js`、`js/flasher.js`），全部 `200 OK`，`0` 控制台错误，`0` 第三方域名请求，且确认 `vendor/esptool-js/bundle.js` **未被初始加载**。

---

## 4. 自动化测试与浏览器实测结果（W11）

### 4.1 自动化测试（`node --test website/tests/*.test.mjs`）

最近一次全量运行：**17 / 17 通过**（0 失败，耗时 ~598 ms）：

| 测试文件 | 证据类型 | 覆盖范围 | 结果 |
| --- | --- | --- | --- |
| `website/tests/firmware.test.mjs` | **真实镜像数据 + 单元测试** | `md5Hex` 与 Node `crypto` 一致性；仓库全部 14 个 `build/CyberTerm-V*.bin` 通过校验且 SHA-256/MD5 吻合；拒绝空文件、过小、超 3 MiB、合并镜像、非法魔数、错芯片 ID、引导镜像、截断/额外字节、XOR 损坏、内置 SHA-256 损坏及未登记镜像；标准 `app3M_fat9M_16MB` 分区表生成与 `EXPECTED_PARTITION_SHA256` 完全一致；拒绝异常/不匹配分区表 | **5 / 5 通过** |
| `website/tests/flasher.test.mjs` | **Mock 测试（不替代真机）** | 非 HTTPS / 缺 Web Serial / 缺 Web Crypto 环境检测；权限取消非严重报错与 `PORT_BUSY` 分类；设备/文件变更使确认失效、未勾选板型确认拒绝、并发双击不重复触发写入；SDM / 非 ESP32-S3 / Flash 加密 / 非 16MB / 分区表不匹配均在写入前拦截（`writeFlash` 从未调用）；主路径 `default_reset`→`no_reset` 回退、`0x10000` + `eraseAll: false` + `keep` 参数、单调进度、`SPI_FLASH_MD5` 校验、`hard_reset`、DSR 有响应与无响应均诚实进入 `WrittenUnconfirmed`；设备 MD5 不匹配、写入断线、写入无进展超时均明确失败并释放传输；日志限 200 行 / 32 KiB | **8 / 8 通过** |
| `website/tests/static-audit.test.mjs` | **静态审计** | 零外部 CDN/字体/脚本/上传请求、零 `innerHTML`；初始页面不静态加载 `esptool-js`；`bundle.js` 与 `LICENSE` 实测 SHA-256 与 `vendor/MANIFEST.md` 一致；`<noscript>`、`aria-live`、原生 `<details>` 存在 | **4 / 4 通过** |

### 4.2 本地浏览器视觉与响应式实测（`http://localhost:18080/`）

- **1280×800（桌面）**：`0` 控制台错误，`0` 失败请求，`5` 个同源请求（不含 `bundle.js`），`#btn-start` 初始禁用，`0` 横向溢出（`htmlWidth = 1265`, `maxRight = 1265`），FAQ 与技术细节 `<details>` 展开/收起正常。
- **360×780（移动）**：`0` 横向溢出（`htmlWidth = 345`, `maxRight = 345`）；三个主操作按钮 `#btn-connect`、`#btn-file`、`#btn-start` 实测高度均为 **`46.56 px`**（满足 `>= 44 px`）。
- **320×640（窄屏移动）**：折叠及全部 5 个 `<details>` 展开状态下均为 `0` 横向溢出（`htmlWidth = 305`, `maxRight = 305`）。
- **巡检即时修复项**：已按浏览器巡检反馈为隐藏 `<input type="file" id="file-input">` 补充 `tabindex="-1" aria-hidden="true"` 避免重复焦点停靠，并消除 `.tech-details` 与相邻分隔线的双重细线。

---

## 5. W01–W11 与 ROADMAP P01–P04 验收状态总表

| 编号 | 验收项 | 当前状态 | 证据说明与未验证边界 |
| --- | --- | --- | --- |
| W01 | 单页、低调美观、桌面与 360px/320px 无横向溢出 | **已通过（本地浏览器实测）** | 已通过桌面 1280px、移动 360px/320px 截图与布局测量，三色克制，零横向溢出 |
| W02 | 禁用 JS 可读、不支持 Web Serial 清晰提示、无障碍与触控可用 | **部分通过（静态 + 浏览器/单测）** | `<noscript>`、环境检测、46.56px 触控高度、语义地标与焦点轮廓已验证；实体手机浏览器与读屏软件实测待补充 |
| W03 | 无 CDN/第三方请求、无上传、依赖与许可证可追溯、可独立部署 | **已通过（静态审计 + 浏览器实测）** | 5 个同源初始请求，`MANIFEST.md` SHA-256 核验通过，发布白名单已明确 |
| W04 | 各类无效/不匹配输入及并发/旧回调/换设备文件不绕过确认 | **已通过（真实镜像校验 + 状态机 Mock 测试）** | 14 个正式镜像与异常镜像、确认失效与双击防护已通过；真机端口切换待 W05/W08 补充 |
| W05 | 真机识别、ROM 模式、匹配分区写入、设备端校验、重启与 NVS 保留 | **未验证（阻塞：待用户授权真机烧录）** | 仅完成 mock 验证，禁止未经授权连接真机写入；需用户授权并在真机记录前后 NVS 保留对比 |
| W06 | 真实/明确口径进度、无虚假 100%、不把写入成功当启动成功 | **已通过（Mock 测试 + 代码核验），真机待复核** | 压缩传输口径、单调递增、设备端 MD5 独立阶段与 `WrittenUnconfirmed` 已通过 mock 验证 |
| W07 | 应用响应能力与诚实降级（自动/人工/无法确认分开） | **设计与 Mock 已完成，真机待实测** | 已核对 `Console.cpp` Local TTY 行为并实现无副作用 DSR 探针及诚实降级；真机重枚举行为待实测 |
| W08 | 权限取消、串口占用、断线、超时、校验失败、重枚举与手工恢复 | **Mock 已覆盖；真机与授权中断恢复未验证** | 异常路径已通过 mock 验证；按 §10 要求须先在真机确认手工恢复，再经单独授权执行中断测试 |
| W09 | Ubuntu/Nginx HTTPS、证书续签、MIME、缓存、安全头与回退 | **配置与说明已完成；真实服务器部署未验证** | `website/deploy/nginx-vimer.top.conf` 与 `DEPLOY.md` 已就绪；未修改真实服务器、DNS 或申请证书 |
| W10 | 记录各资产精确字节数及加载表现，初始不包含烧录库 | **已通过（实测）** | 初始加载 `73,505 B`（5 请求），`bundle.js` `337,121 B` 确认按需加载 |
| W11 | 测试可复现、明确 mock 不替代真机、记录环境与未验证项 | **已通过** | 本文档完整记录测试命令、基线、实测/mock 边界及未验证项 |
| P01–P04 | 浏览器直连、镜像/分区安全门禁、设备端校验、NVS 保留与恢复原型真机确认 | **未验证（待用户授权真机原型实测）** | 静态实现与 mock 测试已就绪，等待用户授权进入阶段 E 实机验收 |

---

## 6. 阻塞项与待用户确认事项

1. **是否授权连接微雪 ESP32-S3-RLCD-4.2 黑白屏真机执行阶段 E 实机验收**（先只读核验芯片与分区表，再经确认执行 `0x10000` 升级与 NVS 保留核查、重启 DSR 实测及手工下载模式恢复演练）？
2. **是否授权将本候选提交推送至远端 `origin/website` 分支**？
3. **如暂不执行真机烧录，是否希望先仅上线项目介绍页，或等真机验收通过后再整体部署至 `vimer.top`**？
