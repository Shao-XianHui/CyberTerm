# CyberTerm 从 Git 恢复工作区 · Windows x64

所有相对路径以包含 `cyberterm.ps1`、`rlcd.ps1` 和 `CyberTerm\` 的仓库根目录为基准。工作区内安装的依赖全部归入 `.cyberterm\`，由脚本自动创建并由 Git 忽略。系统级 Git、PowerShell、Python 和可选 MSYS2 沿用 Windows 安装路径。普通 Windows 用户即可本地编译。新电脑不需要旧电脑的 E 盘、Anaconda、全局 Arduino IDE、WSL 或 X5。

## 1. 准备电脑

安装 [Git for Windows](https://git-scm.com/install/windows)、[PowerShell 7](https://learn.microsoft.com/powershell/scripting/install/install-powershell-on-windows) 和 [Python 3.12 x64](https://www.python.org/downloads/windows/)。安装 Python 时启用 PATH、pip 和 venv。也可以在有 WinGet 的电脑上按缺项安装，安装后重开 pwsh。

~~~powershell
winget install --id Git.Git -e
winget install --id Microsoft.PowerShell -e
winget install --id Python.Python.3.12 -e
~~~

在 PowerShell 7 检查环境。使用 Windows 自带的 curl.exe、tar.exe 和 subst.exe，避免误调用 Git Bash 或 MSYS2 同名工具。

~~~powershell
$PSVersionTable.PSVersion
git --version
python.exe -V
Get-Command "$env:SystemRoot\System32\curl.exe","$env:SystemRoot\System32\tar.exe","$env:SystemRoot\System32\subst.exe"
~~~

没有仓库时用用户提供的实际远程地址执行 `git clone <仓库地址> <本地目录>`。已有仓库时先检查 `git status -sb` 和 `git remote -v`。仅在用户要求拉取且上游已配置时执行 `git pull --ff-only`。不清除本地修改、覆盖未跟踪文件或猜测远程地址。以下命令从项目根目录运行。

## 2. 选择一种初始化方式

| 使用目标 | PowerShell 7 命令 | 会取得的文件 |
|---|---|---|
| 仅在 Windows 编译固件 | `.\cyberterm.ps1 Init -BuildOnly` | 微雪厂商仓库、Arduino CLI、ESP32 芯片包及编译工具 |
| 一般开发 | `.\cyberterm.ps1 Init` | 上述内容和独立 Python 环境 |
| 经 X5 联调 | `.\cyberterm.ps1 Init -WithX5` | 上述全部和用于比对的 ARM64 esptool |

三选一。初始化不连接 X5，不修改网络、开机服务、全局 Python 包或系统 PATH。Python 不在 PATH 时给 Init 传 `-Python 'C:\实际路径\python.exe'`，仅编译模式下后续命令也传该参数。首选完整的 Python 安装目录，避免应用商店占位程序。编译脚本会短暂映射空闲盘符来处理中文路径。

~~~powershell
.\cyberterm.ps1 Doctor
foreach ($board in 'Mono','4.2C') {
    .\cyberterm.ps1 Build -Board $board -DefaultFeatures
    .\cyberterm.ps1 Plan -Board $board
}
~~~

Build 自动调用 Plan。两个[独立输出目录](../../../CyberTerm/tools/README.md)均应有 `CyberTerm.ino.bin`、配套 ELF 和 MAP、`CyberTerm.ino.partitions.bin`、`manifest.json` 和 `flash_args`，计划显示 `0x10000` 及 SHA-256。不要拿合并镜像覆盖应用分区。新编译的哈希可因版本或环境变化而不同，不得覆盖历史校验清单。对已初始化工作区，普通 pull 后先 Doctor；依赖或版本变化时再重跑相应 Init。

## 3. 下载来源和精确落点

~~~text
仓库根目录/
  .cyberterm/                 本机状态，全部忽略
    ESP32-S3-RLCD-4.2/        厂商源码和 U8g2
    tools/                    Arduino CLI、ct-venv 和 ARM64 工具副本
    libraries/ssh-client/     开发版 SSH 客户端，独立于厂商源码
    downloads/                cli.zip、packages、pip 缓存、离线安装包
    data/                     Arduino 索引、核心、编译工具
    build/                    固件、Arduino 缓存、Windows 测试中间文件
    tmp/                      安装、编译及测试临时目录，脚本退出时恢复原环境变量
    CyberTerm/                实拍证据、历史镜像和键盘诊断
    RDK-X5-RLCD-Terminal/     已核验的 known_hosts、原型实拍及日志
    build.log                 最新编译日志，烧写和监视日志也在本层
~~~

清理时只选择已确认可再生的缓存，勿整目录删除。需要换电脑时将私有材料单独备份。

下表用于核对或手动补齐。Init 的实现见工作区 `CyberTerm\tools\init-windows.ps1` 和 `rlcd.ps1`。

| 内容 | 下载或缓存 | 解压或安装结果 |
|---|---|---|
| [微雪官方源码](https://github.com/waveshareteam/ESP32-S3-RLCD-4.2) | 固定提交 `f7ba4c49773d4a285491916a797783b82cb8ef6f`，亦可用[该提交的 ZIP](https://github.com/waveshareteam/ESP32-S3-RLCD-4.2/archive/f7ba4c49773d4a285491916a797783b82cb8ef6f.zip) | 将 ZIP 内带哈希的顶层目录改名为`.cyberterm\ESP32-S3-RLCD-4.2`，直接包含 `.github\product.json`、`examples\arduino\libraries\U8g2\library.properties`，保留隐藏目录 |
| [Arduino CLI 1.6.1 Windows 64 位](https://downloads.arduino.cc/arduino-cli/arduino-cli_1.6.1_Windows_64bit.zip) | `.cyberterm\downloads\cli.zip`，脚本校验并展开 | `.cyberterm\tools\arduino-cli.exe`，不多套一层文件夹 |
| [Espressif 开发板索引](https://espressif.github.io/arduino-esp32/package_esp32_index.json) | `.cyberterm\data\package_esp32_index.json`，安装包缓存 `.cyberterm\downloads\packages\` | Arduino CLI 安装 `esp32:esp32@3.3.12` 到 `.cyberterm\data\packages\esp32\hardware\esp32\3.3.12\`，配套工具在 `.cyberterm\data\packages\esp32\tools\` |
| U8g2 2.36.18 | 与微雪仓库一同获取 | 使用上面的厂商 libraries，勿另装同名库。libvterm 0.3.3 已在项目 `CyberTerm\firmware\CyberTerm\src\vterm\` |
| [LibSSH-ESP32 5.10.0](https://downloads.arduino.cc/libraries/github.com/ewpa/LibSSH_ESP32-5.10.0.zip) | `.cyberterm\downloads\LibSSH_ESP32-5.10.0.zip` | 开发版执行 Init 后生成 `.cyberterm\libraries\ssh-client\LibSSH_ESP32-5.10.0\`，禁用服务端和调用跟踪，排除 SCP。只对 CyberTerm 正式 sketch 加载。离线安装复制 ZIP 后运行 Init，勿直接覆盖厂商库 |
| Python 工具 | 由 `CyberTerm\tools\requirements-windows.txt` 从 PyPI 安装 Pillow、Paramiko 和 pyserial | `.cyberterm\tools\ct-venv\Scripts\python.exe`，验证导入后写入 ready 标记，统一入口自动选择。旧 .venv 无需复制 |
| [esptool 5.3.1 Linux ARM64](https://github.com/espressif/esptool/releases/download/v5.3.1/esptool-v5.3.1-linux-aarch64.tar.gz) | `.cyberterm\downloads\esptool-v5.3.1-linux-aarch64.tar.gz` | 仅提取 `.cyberterm\tools\esptool-linux-aarch64\esptool`。供 Windows 工具比对 X5 文件，不在 Windows 上运行 |
| [MSYS2](https://www.msys2.org/) 可选 | 安装器默认 `C:\msys64` | 仅本机 C/C++ 测试需要，见下一节 |

ZIP / tar.gz 文件 SHA-256，手动下载后用 `Get-FileHash -Algorithm SHA256` 核对。不要把不同版本的散装工具混合进同一目录。

~~~text
af2575009a30a0e7963985322857c8ec2439f8ed026c06f293219ee314f99d87  cli.zip
e1b6ab338ff2087ab4427363350849416c371f90ae675d1304c6b78721e5b9e3  LibSSH_ESP32-5.10.0.zip
dd2613cdc8e73d1200a3daff2025ff51daa5bbdb3a352fe35d6b7377891aecc8  esptool-v5.3.1-linux-aarch64.tar.gz
~~~

手工补装时，把微雪源码和 CLI 压缩包放入上表目录，在工作区根目录执行 `.\cyberterm.ps1 Init -BuildOnly`。Arduino 包由 CLI 解压，不能只拷贝 platform.txt。离线迁移可从同版本可信 Windows x64 主机按原层级复制 .cyberterm 内的厂商目录、tools 下的 CLI、data 和 downloads 缓存；虚拟环境在目标机重建。离线 Python 可在相同 Python 版本的联网机用 `python.exe -m pip download --only-binary=:all: -r CyberTerm\tools\requirements-windows.txt -d .cyberterm\downloads\wheels`，拷贝到目标的 .cyberterm/downloads/wheels 后，在目标机临时设置 `$env:PIP_NO_INDEX='1'` 和 `$env:PIP_FIND_LINKS=(Resolve-Path .\.cyberterm\downloads\wheels).Path`，运行 Init 后关闭该 PowerShell 窗口。

## 4. 按需启用测试和设备

- 本机测试需使用标准 Init 或 Init -WithX5。打开 MSYS2 UCRT64 终端，按 [MSYS2 GCC 包说明](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-gcc) 执行 `pacman -S --needed mingw-w64-ucrt-x86_64-gcc`。回 PowerShell 执行 `.\cyberterm.ps1 Test`。自动检查 C、D 盘的 msys64 下 ucrt64 和 mingw64，其他路径先设 `$env:CYBERTERM_MINGW_BIN='F:\msys64\ucrt64\bin'`。无需 Replay 即可完成 Windows 验收。
- K99 探针需要 pyserial，完整初始化后可用 `.\.cyberterm\tools\ct-venv\Scripts\python.exe .\CyberTerm\experiments\K99Probe\watch_ble.py 120`。只适用于运行该探针的直连屏。
- 独立 SSH 回归用 `.\cyberterm.ps1 SshTest`。需完整 Init、64 位 MSYS2 MinGW GCC、OpenSSL 3、zlib 和 winpthreads。已验证 MINGW64 环境。脚本将 [Windows 测试库](https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-libssh-0.11.2-1-any.pkg.tar.zst) 缓存至 `.cyberterm\downloads`，按 `CyberTerm\tests\ssh\test.ps1` 中的 SHA-256 校验并提取至 `.cyberterm\build\ssh-loopback\mingw64`。该库仅用于本机回环，不进入固件。离线时提前放好同名原包即可。
- 仅当需用 `docs/render_docs.py` 本地重新渲染 PDF 时，才需要 `.\.cyberterm\tools\ct-venv\Scripts\python.exe -m pip install reportlab pypdf` 和 Windows 微软雅黑字体（历史 PDF 已于 V1.9.6 逐页核验后退出仓库维护，正文统一以 Markdown 维护）。
- `.cyberterm\RDK-X5-RLCD-Terminal\known_hosts`、实拍、日志和历史应用镜像由 Git 忽略。新电脑通过可信备份恢复已核对的主机公钥，或通过独立可信渠道核对 X5 的 SSH 主机指纹后再保存。不得跳过主机密钥校验。没有这些文件时仍能编译。设备主动操作另按 `CyberTerm\tools\README.md` 执行。Init -WithX5 不负责安装 X5 系统组件。
- 如需在另一台电脑上启用本 AI 技能（以 Codex 为例），复制仓库 `skills\cyberterm` 整个目录到 `$CODEX_HOME\skills\cyberterm`，未设置 `CODEX_HOME` 时用 `$HOME\.codex\skills\cyberterm`（其他兼容 `SKILL.md` 的 AI 智能体按各自技能目录规则加载）。已有同名技能先比较差异，保留 `agents` 与 `references` 子目录。普通 Git pull 不会自动刷新用户目录副本。

## 5. 失败时如何恢复

- 厂商目录已存在但版本不同，先查看 `git -C .cyberterm/ESP32-S3-RLCD-4.2 status -sb` 和 `git -C .cyberterm/ESP32-S3-RLCD-4.2 rev-parse HEAD`。保留本地修改。ZIP 版没有 Git 元数据，脚本只检查核心版本和字体库版本，需要人工确认 ZIP 来源。
- 若 Python 来自 MSYS2，venv 可能生成 bin 而不是 Scripts。先用 `python.exe -c "import sys,sysconfig; print(sys.executable,sysconfig.get_platform())"` 检查是否为 win-amd64。若已有错误环境，先把 .cyberterm\tools\ct-venv 移到其他空位置留存，再通过 -Python 指定原生 Windows 解释器重试。
- CLI 索引更新失败先检查 HTTPS、代理和目录权限。已有 `.cyberterm\data\package_esp32_index.json` 而包下载 HEAD 失败时，运行 `.\rlcd-cache.ps1` 校验或补齐 Windows 缓存，再重跑 Init。缺失索引时先修复索引下载。
- 脚本无法执行时确认在 pwsh 7 中，核对脚本来源与组织执行策略。USB 或 RNDIS 探测受限不影响离线编译；不可把主机架构、固件板型和连接端口混为一谈。
- SSH host pin、归档镜像、ARM64 工具和测试编译器均按用途检查。Doctor 不证明硬件在线，也不替代实际编译。
