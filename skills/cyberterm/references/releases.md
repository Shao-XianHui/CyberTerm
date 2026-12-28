# CyberTerm 固件发布和资源计算

在有 `cyberterm.ps1` 的工作区根目录运行 PowerShell 7。历史正式版只适用于黑白板。V2.1 为两个独立的应用候选，直连按[各板实际布局](../../../docs/hardware/README.md)分别校验。当前两种编译目标均为 3 MiB app0。实际设备须另验，禁止将历史黑白板实测结论用于三色板。

## 选择发布镜像

1. 查看 `git status -sb` 和 `build/README.md`。使用用户指定的版本号，格式为 `V主.次` 或 `V主.次.修订`，按数字递增。V0.6 和 V0.6.0 视作同一版。不能覆盖旧镜像或重写历史行。若用户只要对比数据，运行 CheckReleases，直接读表，无需创建版本。
2. 按[工具说明](../../../CyberTerm/tools/README.md)执行 SshTest、两板默认 Build、逐板 Plan。已有验收镜像先核对 SHA-256，重编会产生新身份。候选写入前保持干净提交，先归档再改报告。
3. 脚本对两个目录分别核验有效应用段、分区、选项、配套 ELF 和清单。要求同一当前提交、版本、默认 Feature，拒绝过期、脏构建或交叉配对。正式发布需另行评审，当前工具只允许本机候选归档。
4. V0.5 是历史基线。原始实测镜像的 SHA-256 见 `CyberTerm/firmware/artifacts/rlcd42-mono/SHA256SUMS`，资源数据见 `CyberTerm/firmware/README.md`，实机验收见 `docs/verification/README.md`。迁移目录后的重编镜像多 32 B，不能替换基线。

## 生成与复核

以下命令以尚未归档的 V2.1 为例，已归档的版本只用 CheckReleases。归档不重编、不签名、不操作设备。

~~~powershell
$v = 'V2.1'
$images = @("build/CyberTerm-$v-Mono.bin","build/CyberTerm-$v-4.2C.bin")
.\cyberterm.ps1 CheckReleases
.\cyberterm.ps1 Plan -Board Mono
.\cyberterm.ps1 Plan -Board 4.2C
.\cyberterm.ps1 Release -Candidate -Version $v -Board Mono,4.2C
.\cyberterm.ps1 CheckReleases
Get-FileHash -Algorithm SHA256 -LiteralPath $images
git diff -- build/README.md
git status --short --untracked-files=all -- build
~~~

任何一步失败都先排查。核对发布镜像哈希与候选镜像一致，旧行不变，表格末尾标记前按 Mono、4.2C 顺序只新增两行。仓库根目录 `build/` 平铺各版应用镜像，只用一份 `build/README.md`。不建版本子目录，不另存单版报告、校验清单、ELF、合并镜像或编译日志。用户只要准备文件时到此结束。

## 统计口径

统一使用字节。1 KiB = 1,024 B，1 MiB = 1,048,576 B。所有百分比用原始字节数相除后乘 100，最终保留两位小数。不要沿用 Arduino 控制台截断的整数百分比。具体实现见工作区 `CyberTerm/tools/release.py`。

| 列 | 取值或计算 |
|---|---|
| 固件、日期、SHA-256 | 链接指向相同版本的 .bin，取本地归档日期和完整应用文件的 SHA-256 |
| 镜像 B、较上版 B | 应用 .bin 实际长度 N，含头部、对齐与校验。增量为 N 减同板上一版镜像长度，保留正负号，首版写 — |
| 占 APP、APP 剩余 B | 当前 app0 从 0x10000 开始，大小 0x300000。占比为 N ÷ 3,145,728，剩余为 3,145,728 − N。不能合计两个 OTA 槽 |
| 占 Flash | N ÷ 16,777,216。只计算本镜像对板载 Flash 的占用 |
| 程序 B、静态 RAM B | 用 xtensa-esp-elf-size -A 读取相配的 ELF，按 ESP32 Arduino 3.3.12 的 platform.txt 中 recipe.size.regex 和 recipe.size.regex.data 分别求和，与同次构建摘要核对 |
| 占 RAM 预算、占片内 SRAM | 静态 RAM 字节数 R 分别除以 boards.txt 的 esp32s3.upload.maximum_data_size（327,680）和物理 SRAM（524,288）。均不能表示运行时剩余堆 |

[微雪规格](https://docs.waveshare.net/ESP32-S3-RLCD-4.2/)为 16 MiB Flash、512 KiB SRAM、8 MiB PSRAM。程序统计值与实际写入长度不同。不能把运行时 PSRAM、任务栈或堆的未测值填成零。CheckReleases 复算文件长度、增量、占比、校验和及版本顺序，历史 ELF 不随固件发布，故不能独立还原历史程序和静态 RAM 数值。

## 提交版本库

用户要求提交时，逐项检查暂存区，只提交本版镜像和共享表。首版需确认 .gitignore 放行版本镜像及共享表，.gitattributes 将镜像视为二进制。不要执行 git add .，保留无关修改。

~~~powershell
git add -- build/README.md $images
git diff --cached --stat
git diff --cached --check -- build/README.md
git commit --only -m "Stage CyberTerm $v candidates" -- build/README.md $images
git show --stat -1
.\cyberterm.ps1 CheckReleases
~~~

核对提交只涉及预期文件，报告本地提交号、镜像大小、占比及相对上一版的变化。仅在用户要求时推送、打标签或创建远程发布。
