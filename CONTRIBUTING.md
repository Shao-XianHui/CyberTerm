# 从克隆到第一次贡献

当前正式发布固件为 [V2.7 Mono 与 4.2C](build/README.md)，架构与三层工程契约见 [系统架构与工程契约](docs/architecture/系统架构与工程契约.md)，模块扩展基础见 [V1.4 核心重构与测试指南](docs/history/releases/V1.4.md)。当前官方构建与测试工具仅支持 **Windows x64、PowerShell 7**（不宣称跨平台已支持）。编译和本机测试无需设备、X5、Arduino IDE、WSL 或作者的私有文件。

## 1. 获取代码

安装 Git for Windows、PowerShell 7 和 Python 3.12 x64（启用 PATH、pip、venv）。打开 PowerShell 7，复制仓库页面的克隆地址。已有代码时在仓库根目录直接从校验开始。

~~~powershell
$repo = Read-Host '粘贴仓库克隆地址'
git clone $repo CyberTerm-dev
Set-Location CyberTerm-dev
.\cyberterm.ps1 CheckReleases
~~~

看到 `OK: build/README.md and release images` 表示版本表和镜像匹配。只体验发布版可直接去第 3 节。参与开发先做第 2 节和第 4 节。

## 2. 从源码编译，无需接板

~~~powershell
.\cyberterm.ps1 Init -BuildOnly
foreach ($board in 'Mono','4.2C') {
    .\cyberterm.ps1 Build -Board $board -DefaultFeatures
    .\cyberterm.ps1 Plan -Board $board
}
~~~

首轮联网下载微雪源码、SSH 客户端、Arduino CLI 和 ESP32 工具链，保存在忽略目录 `.cyberterm/`。本机仅工具包缓存就约 1.87 GiB，解压和构建还需额外空间。以后通常只需 Build。成功时输出应用大小、地址 `0x10000` 和 SHA-256，Mono 与 4.2C 的 `CyberTerm.ino.bin` 分别位于 `.cyberterm/build/CyberTerm/` 和 `.cyberterm/build/CyberTerm-4.2C/`。自 V2.1 起执行[双板成对发布](skills/cyberterm/references/releases.md)，两板开发写入按各自真实分区核验。同一源码重编哈希可能不同。不要覆盖根目录 `build/` 的历史镜像。

V1.9.4 起支持静态编译特性裁剪：`CyberTerm/firmware/CyberTerm/src/config/Features.h.example` 纳入版本管理，首次 `Init` 或 `Build` 在本地缺失时自动复制为忽略文件 `Features.h`（绝不覆盖已有本地配置）。修改 `Features.h` 中的 `0/1` 开关即可裁剪 L2/L3 扩展；需要忽略本机配置按官方默认构建时使用 `.\cyberterm.ps1 Build -DefaultFeatures`，临时单次覆盖可使用 `-FeatureOverride CT_FEATURE_PING=0,CT_FEATURE_SCP=1`。

遇到问题先执行 `.\cyberterm.ps1 Doctor`。仅编译时可忽略 X5、摄像头、主机测试编译器和可选 Python 包缺失。Python 路径、下载中断、校验、离线包和重新初始化见 [Windows 初始化指南](skills/cyberterm/references/windows-setup.md)。请勿提交缓存或本机配置。

如果 Arduino CLI 下载中断，重新运行 Init 即可。也可从上面指南的官方链接另行下载相同版本的 Windows 64 位压缩包，放到 `.cyberterm/downloads/cli.zip` 后重试。脚本会校验再解压。若 ESP32 包下载失败且已有 `.cyberterm/data/package_esp32_index.json`，先运行 `.\rlcd-cache.ps1` 再重试 Init。

## 3. 选择发布镜像与恢复旧版

从[资源表](build/README.md)按板型下载正式版并核对 SHA-256。自 [V2.6](docs/V2.6详细设计.md) 起，两板统一采用 `ct_16m_ota4m_v1`，普通升级目标均为 `0x10000` 的 4 MiB `app0`。V2.5 及以前的 Mono 3 MiB `app0` 和 4.2C 原厂 8 MiB `factory` 仅用于对应历史版本。实读布局或启动条件不匹配时停止。请按[工具说明](CyberTerm/tools/README.md)核验身份、分区和启动条件。维护者使用原始构建配套文件验证归档，单独下载的 BIN 缺少这些文件。

### 仅供历史黑白版回退（会覆盖当前应用）

仅适用于已有匹配引导程序、从 `app0` 启动的 **ESP32-S3-RLCD-4.2 黑白非触摸版**。空白板、三色板、未知引导布局或启用 Flash 加密的设备**严禁执行**。先确认原应用有可用的恢复镜像。退出活动会话，关闭串口软件，直连一块目标板，核对设备管理器中的端口。下列命令分两段执行（示例以历史版 `CyberTerm-V1.9.5.bin` 为例，亦可在回退时替换为 `CyberTerm-V1.0.bin` 等对应历史镜像）。

**准备工具并只读核对分区**。读分区会复位设备。已完成第 2 节时直接使用本地工具，否则仅安装独立 esptool 环境。

~~~powershell
$esp = '.\.cyberterm\data\packages\esp32\tools\esptool_py\5.3.1\esptool.exe'
if (!(Test-Path $esp)) {
    python.exe -m venv .cyberterm\flash-env
    if ($LASTEXITCODE) { throw '创建环境失败' }
    .\.cyberterm\flash-env\Scripts\python.exe -m pip install esptool==5.3.1
    if ($LASTEXITCODE) { throw '安装 esptool 失败' }
    $esp = '.\.cyberterm\flash-env\Scripts\esptool.exe'
}
$port = Read-Host '输入已核对的端口，如 COM11'
if ($port -notmatch '^COM[0-9]+$') { throw '请输入实际 COM 端口' }
$table = ".\.cyberterm\partitions-$port-$([guid]::NewGuid()).bin"
& $esp --chip esp32s3 --port $port read-flash 0x8000 0xc00 $table
if ($LASTEXITCODE) { throw '分区读取失败，停止' }
Get-FileHash $table
~~~

**确认写入**。在同一 PowerShell 窗口中执行，期间不要换板。分区校验值与 [ct.py](CyberTerm/tools/ct.py) 一致。只更新 `app0`，不写引导、分区表或 NVS。

~~~powershell
& {
    $ErrorActionPreference = 'Stop'
    if ($port -notmatch '^COM[0-9]+$' -or $LASTEXITCODE -ne 0 -or (Get-FileHash $table -ErrorAction Stop).Hash -ne 'ACE02503447D0F470692E65FA76002F2D77A92DC81CD3813D8AA66718D716DA9') {
        throw '分区不匹配或读取失败，停止'
    }
    .\cyberterm.ps1 CheckReleases
    & $esp --chip esp32s3 --port $port write-flash 0x10000 .\build\CyberTerm-V1.9.5.bin
    if ($LASTEXITCODE) { throw '写入失败，请保留错误信息并检查连接' }
}
~~~

确认写入校验通过，复位后应出现 CyberTerm 启动画面。没有蓝牙键盘时参考 [PuTTY 笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)，在首页按住 KEY 1–3 秒松开进入 `PC keys / COM`，F12 → 2 配网，首页 2 进入 SSH。回退旧版时注意 V1.9.5 草稿/带点别名降级限制，重新核对板型、端口和分区后重复本节。保留 NVS 意味着原配置仍可能存在。

上述历史应用流程只适用于黑白板。自 V2.1 起两板开发须单独授权并先[核实并私下登记设备身份](CyberTerm/tools/README.md)。直连用 FlashDirect 显式指定板型与端口。按版本复核启动布局。均只写应用。`cyberterm.ps1 Flash -Board Mono` 走原开发环境的 X5，绑定特定 USB 序列号和主机信任记录，其他板卡不能直接复用。勿用通用示例的 Flash 或串口监视器操作正式登录端口。

## 4. 修改、测试和提交

新增功能、调整行为或重构前，先按 [DSL 优先审查原则](AGENTS.md) 评估命令和脚本影响，并按 [仓库结构与文件归属规范](docs/REPOSITORY_STRUCTURE.md) 核对文件落点。使用 [功能设计模板](docs/功能设计模板.md) 记录设计。提交合并请求时写明 DSL 决策、文件归属检查与分层验证结果（遵守 [测试验收与证据分级](docs/quality/测试验收与证据分级.md)），已有分析可直接链接。纯视觉改动可以简写为“仅调整字形缩放，命令、脚本和状态输出保持不变”。

1. 从最新主分支创建小分支，如 `git switch -c fix/ssh-cleanup`。在 [固件目录](CyberTerm/firmware/CyberTerm/) 找到模块，在 [tests](CyberTerm/tests/) 添加能重现问题的用例。
2. 运行完整 Init。按 [MSYS2 安装说明](skills/cyberterm/references/windows-setup.md) 安装 GCC。普通测试用 UCRT64，SSH 回环另需匹配的 64 位 MinGW、OpenSSL 3、zlib 和 winpthreads。
3. 在根目录运行下列命令。SSH、网络或输入分流相关改动用 `SshTest` 替代 `Test`，它包含基础回归。回环仅使用本机 `127.0.0.1`，无需真实主机账号。

~~~powershell
.\cyberterm.ps1 Init
.\cyberterm.ps1 Test
.\cyberterm.ps1 Build
git diff --check
git status -sb
~~~

4. 按文件暂存，检查 `git diff --cached` 后提交。在有权限的仓库或个人分支发起合并请求。说明复现步骤、改动、测试结果、文件归属检查和未测项。性能提交附同条件前后数据，严格区分模拟、回环与实机。不要附真实按键、凭据、主机指纹、设备标识、私人照片或原始日志。维护者按[发布流程](skills/cyberterm/references/releases.md)归档两份候选，逐板验收后执行 `Release -Board Mono,4.2C -Version $v` 和 `CheckReleases`。
