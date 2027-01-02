# CyberTerm 开发工具

首次检出或更换 Windows 电脑时，先读 [Windows 初始化指南](../../skills/cyberterm/references/windows-setup.md)。初始化只准备电脑，不会触发烧写、SSH 登录或 X5 系统配置。

在工作区根目录用 PowerShell 7 运行 [cyberterm.ps1](../../cyberterm.ps1)。不带参数只检查本机。自 V2.1 起共用一套源码（当前正式版为 V3.2）。**日常开发默认采用极速 Dev 模式**（单板增量并行编译/测试、独立 SSH 回环、`FlashDirect` 允许脏工作区快速写入 `0x10000` 同时保留 USB 序列号防混刷与 MD5 校验）；**正式发布前加 `-Strict`（或执行 `Release` / `-Candidate`）触发完整双板严格门禁**。自 [V2.6](../../docs/V2.6详细设计.md) 起两板统一检查 `ct_16m_ota4m_v1` 分区表和 `otadata` 的 `app0` 启动选择。不能用分区表代替板型身份核验。X5 只绑定 Mono。

| 命令 | 用途 | 操作范围 |
|---|---|---|
| `.\cyberterm.ps1 Init` | 准备微雪源码、Arduino CLI、ESP32 工具链及 Python 环境。仅编译加 -BuildOnly，另备 X5 工具加 -WithX5 | Windows 本机下载和解压 |
| `.\cyberterm.ps1 Doctor` | 检查开发文件、可选存档哈希、Python 依赖、MinGW 和 RNDIS 地址 | 仅本机，不修改网络 |
| `.\cyberterm.ps1 Dev -Board Mono -Port COMx` | **日常一键开发闭环**：增量单板编译 + Dev 快速直刷（可选 `-WithTest` 或 `-Case xxx` 先跑增量单测；不带 `-Port` 则仅编译） | 本机缓存 + 指定开发板 `0x10000` |
| `.\cyberterm.ps1 Test` | **Dev 默认**：单板（默认 Mono，可 `-Board 4.2C`）+ `standard` 变体 + 增量多线程编译与并发用例执行。正式发版加 `-Strict` 跑双板 × 5 变体全量回归 | 本机 .cyberterm/build/CyberTerm-host |
| `.\cyberterm.ps1 Test -Case ssh.timeout` | 极速定向测试：跳过无关套件，仅增量编译受影响文件并跑匹配用例（`env.*`/`m4.*` 自动切 `sensor` 变体）；加 `-Strict` 覆盖双板 × 5 变体 | 桌面模拟，无需设备或 SSH 服务器 |
| `python.exe -B CyberTerm/tools/release.py --check-v14` | 核对 Build 产物与 ELF，检查镜像和静态 RAM 相比 V1.3 的增幅均不超过 5% | 只读检查，不发布 |
| `.\cyberterm.ps1 SshTest` | **Dev 默认**：独立运行单板增量 SSH/SSHD/Tunnel/SFTP 回环（不强绑全量 `Test`）。正式发版加 `-Strict` 串跑完整 `Test -Strict` 与双板回环 | Windows x64，仅监听 127.0.0.1 |
| `.\cyberterm.ps1 Build -Board Mono,4.2C -DefaultFeatures` | 增量编译单板或**并行编译双板**（Git 版本信息隔离在每板 `gen/BuildInfo.h`，不破坏 `arduino-cli` 缓存），校验镜像、偏移与分区表 | 写本机 .cyberterm/build 目录，不替换存档 |
| `.\cyberterm.ps1 Plan` | 查看现有构建结果及 SHA256（支持 `-Board Mono,4.2C`） | 离线，标明提交和当前工作区是否匹配，不检查实物 |
| `.\cyberterm.ps1 FlashDirect -Board Mono -Port COMx` | **Dev 默认**：允许脏工作区直接写 `0x10000`（仍强制核对 USB 序列号防混刷 + 写入 MD5 校验）。正式验收加 `-Strict` 或 `-Candidate -Version $v` 启用完整干净提交 + 分区/`otadata` 只读复核 + `verify-flash` | 获授权后写板，仅写 `0x10000` |
| `.\cyberterm.ps1 Build -Board Mono -DefaultFeatures -SshStudy Probe` | [LibSSH 离线实验](../experiments/ssh-reuse/README.md)，可换 4.2C。Empty 为空引用对照，Client 为默认应用 | 离线实验产物在 `.cyberterm/build/ssh-study/`，不生成应用清单 |
| `.\cyberterm.ps1 Replay` | 包含 `Test -Strict`，并在本机 WSL Ubuntu 模拟烧写流程、校验服务配置、捕获一次真实 top 再回放 | 本地伪终端，无实物操作 |
| `.\cyberterm.ps1 Release -Candidate -Board Mono,4.2C -Version $v` | `$v` 为经批准的新版本，校验同一干净提交的默认配置镜像，向[资源表](../../build/README.md)追加两行 | 仅归档候选，不重编、不发布、不连接设备 |
| `.\cyberterm.ps1 Release -Board Mono,4.2C -Version $v` | 两板验收后按[发布流程](../../skills/cyberterm/references/releases.md)核对原始 BIN 和 ELF，逐板统计并一起转为正式版 | 仅更新资源表的两行，不重新编译或操作硬件，不推送 |
| `.\cyberterm.ps1 CheckReleases` | 复核全部版本的镜像、哈希、大小、版本顺序、增量与百分比 | 只读，详见[发布规范](../../skills/cyberterm/references/releases.md) |
| `.\cyberterm.ps1 Status` | 查看主机运行时长、设备、getty 状态、进程名和终端尺寸 | 只读 SSH，无拍照或串口监听 |
| `.\cyberterm.ps1 Flash -Board Mono` | 重新构建，通过 X5 更新应用区并做双向光标应答测试 | 写板端，临时暂停空闲的项目 getty |
| `.\cyberterm.ps1 MigrateCheck -Board <Mono\|4.2C> -Port COMx` | 只读预检设备身份、安全状态、16 MiB Flash 与当前分区布局（`legacy_*` / `unified_v26`） | 仅只读核验，不写入任何字节 |
| `.\cyberterm.ps1 Migrate -Board <Mono\|4.2C> -Port COMx -ConfirmMigrate [-ConfirmCtbakBackup]` | 一次性分区迁移至统一 4 MiB 双 OTA 布局（`ct_16m_ota4m_v1`），前置完整 16 MiB 私有备份校验 | 高风险写板，须维护者单独授权；4.2C 须先完成 `.ctbak` 备份 |
| `.\cyberterm.ps1 RestoreFlash -Board <Mono\|4.2C> -Port COMx -BackupDir <私有备份目录> -ConfirmRestore` | 校验完整 16 MiB 备份清单与 SHA-256 后回写恢复全盘 Flash | 仅用于迁移失败恢复，须维护者单独授权 |
| `.\cyberterm.ps1 Install` | 安装 udev 规则和 systemd 登录模板 | 修改 X5 系统配置，拒绝覆盖不同版本 |
| `.\cyberterm.ps1 Capture` | 已确认画面适合拍摄时抓取一帧，允许 top、htop、vi、vim、vim.basic、nano、less | 摄像头及本地、X5 文件 |
| `.\cyberterm.ps1 PairShots` | 要求前台运行 top，间隔至少四秒抓两张，分别核验 | 同上 |

## 双板构建与核验

在工作区根目录执行。`-DefaultFeatures` 采用受版本控制的示例，不覆盖本机 Features.h。日常开发仍可用 `-FeatureOverride`。每板生成头隔离在各自构建目录下的 `gen/FeatureResolved.h` 与 `gen/BuildInfo.h`，并使用按板型独立的构建锁，因此支持 `Build -Board Mono,4.2C` 并行构建两板且跨提交保持增量缓存。

~~~powershell
.\cyberterm.ps1 Build -Board Mono,4.2C -DefaultFeatures
~~~

[firmware.py](firmware.py) 定义目标与 FQBN。输出在 `.cyberterm/build/` 下的 CyberTerm 和 CyberTerm-4.2C。镜像有效应用段中的 CTFW1 记录包含软件版本、板型、完整 Git 提交、dirty、ping 和 scp。manifest.json 绑定应用、ELF、MAP、构建选项、flash_args、分区和工具信息。Plan 验证配套文件并显示来源。仅提交报告或归档也会改变 HEAD，之后 Plan 可复核旧产物，但不会将其报告为当前提交。摘要用于防误配，不提供签名认证。

复跑[双目标审计](../tests/check_targets.py)时，对每板依次使用 `-DefaultFeatures -FeatureOverride CT_FEATURE_PING=0,CT_FEATURE_SCP=0` 等组合，最后以默认 10 收尾。每次覆盖前向本机独立证据目录的 `<板型>-<ping><scp>/` 复制同次 CyberTerm.ino.{bin,elf,map,partitions.bin}、build.options.json、flash_args、manifest.json 和 sketch/src/config/FeatureResolved.h（只取文件名）。同目录保存 UTF-8 的 build.log 和 plan.log。运行 `python -B -X utf8 CyberTerm/tests/check_targets.py <证据目录> <40位提交>`。仅重建 5767792 的旧格式对照可用 --baseline，旧构建无 manifest。不要提交缓存或生成头。

## 连接与前提

电脑使用 Arduino CLI 和 ESP32 3.3.12，中文路径映射由 rlcd.ps1 处理。完整初始化后优先用 .cyberterm/tools/ct-venv，未初始化时使用 PATH 中的 python.exe，也可用 -Python 指定。Test 支持本机 MSYS2 GCC，Replay 额外需要普通用户的 Ubuntu WSL。不要用 root 执行模拟测试。

[ct.py](ct.py) 固定连接 X5 的 192.168.128.10，使用 .cyberterm/RDK-X5-RLCD-Terminal/known_hosts 中已核对的主机公钥。交互终端按提示输入口令或留空用密钥，自动化可由运行环境临时注入 CYBERTERM_SSH_PASSWORD，避免明文写入脚本、命令历史和日志。不要将密码永久写入系统环境变量。工具不会接受未知主机密钥。电脑闪连网卡通常为 192.168.128.100/24，重启后若出现 169.254 地址先检查该接口和路由。网卡编号不固定。

当前 X5 已有经过验证的 /root/rdk-x5-rlcd-link/esptool 和 /root/cyberterm-rlcd/capture.py。工具会按用途与本地对应副本比对。新装 X5 需先准备 ARM64 esptool、Python 串口和相机依赖。完整镜像、应用分区和本机工具不能混用。

## 更新次序

仅在明确授权、用户退出活动会话、串口软件关闭、设备可恢复后操作。先用 Plan 核对每块板和哈希，上表端口是占位符。直连允许两板同时在场，逐块操作。板型、端口都必须显式给出。

- 通过授权及布局核验后，使用当前干净提交的本机 Build，或显式用 `-Candidate -Version $v` 指定原始归档应用。后者须通过 CheckReleases、原始配套文件、应用逐字节及固件源码树一致性核验。不能用重编副本替换归档。
- 维护者先将实物核对过的唯一 USB 序列号分别私下登记在 `.cyberterm/mono-usb.txt` 和 `.cyberterm/4.2c-usb.txt`，每份一个 12 位十六进制串。可只登记当前板，不能重复、自动学习或提交。重枚举后仍按同一身份复核，严禁依靠端口号猜测板型。
- [direct.py](direct.py) 复核安全状态、芯片身份、16 MiB 容量、3072 B 实际分区表和启动条件。V2.5 及以前核对对应 Mono 3 MiB app0 或[三色原厂 8 MiB factory](../../docs/hardware/ESP32-S3-Touch-RLCD-4.2C.md)。V2.6 起两板工具均要求 `ct_16m_ota4m_v1` 与 app0，拒绝未知或不匹配的布局。仅写 0x10000 的应用，不覆盖引导、分区、NVS 或其他分区。若 Windows 在 1200 bps 复位时中断 I/O，先检查私有日志和同一设备的重枚举结果。仅在确认尚未写入且身份一致时，才可从已核实的下载端口继续。写入失败不自动重试。V2.5 及以前按 3 MiB 评估编译预算，V2.6 起按 4 MiB。
- X5 仅限已绑定的 Mono，使用 Flash -Board Mono。以下为 X5 操作顺序。

1. 日常开发使用 Doctor、Test 或 Replay、Build。查看设备用 Status。看到 login、bash、top、vi 等前台进程时保留现有工作。让使用者保存文件并退出登录后再进行已授权的升级。
2. 更新固件用 Flash。板端仅通过固定 USB 序列号 44:B1:76:A3:2C:08 对应的 by-id 路径定位，实际 ttyACM 编号可变。[烧写脚本](flash-x5.sh) 校验传输和板上 3072 字节分区表，只写 0x10000。不会擦除 NVS 或全盘重刷。临时屏蔽本实例，若原先空闲 getty 正在运行，成功后恢复。写入或 DSR 失败时不主动重启登录，检查日志和镜像再决定如何处理。不要在升级过程中开始登录或拔线。
3. 首次启用登录时才需要 Install。空闲串口先查 DSR，有本项目 getty 时不向登录口发送命令。安装前后核对 Status，预期 18 50 和 active。终端输入仅由用户操作，不向登录会话注入命令。请勿在正式 USB 通道使用监视器、K99Probe 或 X5Mini。
4. 用户在 K99 登录并执行 top 后可以 PairShots。对照两帧的时钟、表头、进程值和底栏。照片存放在 [verification/captures](../../.cyberterm/CyberTerm/verification/captures/)，留意广角镜头拍到周围环境。工具验证 JPEG 尺寸、文件哈希及可读性，画面正确性需要另行看图。仅在确认前台内容可拍摄时使用，禁止拍摄口令、PIN 或私密内容。
5. 重启复查用 Status。ActiveEnterTimestampMonotonic 的单位为微秒。屏端有电池，主机软件重启、USB 热插拔、屏端断电重启需分别记录。详细证据见[验收记录](../../docs/verification/README.md)。

工具的 SSH 临时目录为 /root/cyberterm-stage.*，保留当次文件和日志便于复盘。写入日志回传至 .cyberterm/CyberTerm/verification/flash-*.log。不要自动重试失败的写入。若 SSH 中断，先确认原任务已退出，检查运行时掩码、端口及服务状态。仅当确认是本次操作创建的临时掩码时才解除。

## 验证边界

历史黑白板工具已进行本机构建、Python 单元测试、Linux 离线模拟、真实 top 回放、SSH 本机回环和 X5 只读状态检查。模拟覆盖成功、端口占用、分区不符、写入失败和无 DSR。已用 ct.py 的 flash 流程通过 X5 写入联网开发版，核验应用哈希和终端应答，见[实机记录](../../docs/verification/README.md)。联网功能的操作步骤见[独立联网终端](../../docs/独立联网终端.md)。
