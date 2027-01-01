# CyberTerm 固件发布和资源计算

从 V2.1 起，**每版同时发布 Mono 和 4.2C 两份应用**。在仓库根目录使用 PowerShell 7。至 V1.9.5 的历史版仅限黑白板。先看 `git status -sb` 和[唯一资源表](../../../build/README.md)。只核对已有版本时运行 `.\cyberterm.ps1 CheckReleases`，无需重编。

## 双远端推送

每次获准推送时，同步以下两个仓库，范围限本次授权的分支和标签。发布标签与对应分支一起推送。网站部署和创建平台 Release 需另行授权。

- GitHub（`origin` 拉取地址）为 `https://github.com/Shao-XianHui/CyberTerm.git`。
- CNB（`cnb`）为 `https://cnb.cool/ant-bear-pig/CyberTerm.git`。

1. 用 `git remote get-url --push --all origin` 核对本地设置。若上述两个地址各出现一次，使用 `git push origin` 并显式传入完整 refspec。新克隆不会继承本地推送设置，若 origin 仅指 GitHub，核实 cnb 地址后分别向两端推送相同 refspec。遇到未知地址先停止排查。
2. 用 `git ls-remote` 分别读取两端的目标引用，与本地完整引用的对象 ID 比对。注释标签还需核对解引用后的提交。两端均一致才报告同步完成。
3. 跨平台推送不具备整体原子性。单端失败时报告两端状态，排查后仅补推缺失端。遇到分叉先核对历史，禁止擅自强推、删除引用或覆盖旧标签。令牌只交给凭据管理器，禁止写入 URL、仓库或技能。

## 归档两份候选

确认版本号与固件源码一致，格式为 `V主.次` 或 `V主.次.修订`，按数字递增，缺省修订号按 0。完成源码提交后保持工作区干净。按[工具说明](../../../CyberTerm/tools/README.md)执行以下步骤。已有实测候选时直接进入下一节，避免覆盖原构建。

~~~powershell
$v = Read-Host '本次待发布版本号'
$images = @("build/CyberTerm-$v-Mono.bin","build/CyberTerm-$v-4.2C.bin")
.\cyberterm.ps1 CheckReleases
.\cyberterm.ps1 SshTest
foreach ($target in 'Mono','4.2C') {
    .\cyberterm.ps1 Build -Board $target -DefaultFeatures
    .\cyberterm.ps1 Plan -Board $target
}
.\cyberterm.ps1 Release -Candidate -Board Mono,4.2C -Version $v
.\cyberterm.ps1 CheckReleases
Get-FileHash -Algorithm SHA256 -LiteralPath $images
git diff -- build/README.md
git status --short --untracked-files=all -- build
~~~

任一步失败先排查。两份应用必须来自同一干净提交、同一版本与默认 Feature。脚本分别核验应用、分区、选项、配套 ELF 和清单，校验全部通过后才入表。检查末尾只按 Mono、4.2C 顺序增加两行。保留两板的本机构建目录和清单，直到正式发布结束。`build/` 平铺应用和共享表，不放 ELF、日志、合并镜像或其他报告。

按授权逐项提交候选，确认没有无关文件、私有配置或本机资料。

~~~powershell
git add -- build/README.md $images
git diff --cached --stat
git diff --cached --check -- build/README.md
git commit --only -m "Stage CyberTerm $v candidates" -- build/README.md $images
~~~

## 逐板验收与正式发布

1. 依照[证据分级](../../../docs/quality/测试验收与证据分级.md)逐板留证。烧写须另获授权，按[实际布局](../../../docs/hardware/README.md)核对身份、启动条件与分区。直连写入核验和实机功能验收各自记录。两块板均确认通过后才执行下列命令。发布脚本不连接设备，无法代替人工验收。
2. 继续使用原版本号 `$v`。先提交候选并保持工作区干净。脚本只接受表尾配对的候选，核对固件源码与原提交一致，分别逐字节比对归档应用，并从各自的 ELF 复算程序和静态 RAM。缺任一原构建或任一值不符时停止。不同镜像必须重新验收。

~~~powershell
.\cyberterm.ps1 Release -Board Mono,4.2C -Version $v
.\cyberterm.ps1 CheckReleases
git diff -- build/
~~~

3. 确认两份 BIN 均无变化，仅两行转为正式状态并记录发布日期。按授权提交资源表和验收报告。发布工具不自动提交、推送、打标签或创建远程 Release。旧镜像及其记录不得覆盖。V0.5 的原始实测依据见[固件基线](../../../CyberTerm/firmware/README.md)和[实机档案](../../../docs/verification/README.md)。

## 统计口径

统一使用字节。1 KiB = 1,024 B，1 MiB = 1,048,576 B。所有百分比用原始字节数相除后乘 100，最终保留两位小数。不要沿用 Arduino 控制台截断的整数百分比。具体实现见工作区 `CyberTerm/tools/release.py`。

| 列 | 取值或计算 |
|---|---|
| 固件、日期、SHA-256 | 链接指向相同版本的 .bin，候选取归档日期，正式版取发布日期和完整应用文件的 SHA-256 |
| 镜像 B、较上版 B | 应用 .bin 实际长度 N，含头部、对齐与校验。增量为 N 减同板上一正式版镜像长度，保留正负号，首版写 — |
| 占 APP、APP 剩余 B | V2.5 及以前两板按 3,145,728 B（3 MiB）编译上限计算（4.2C 正式行斜线后另列 8 MiB factory）；**自 V2.6 起双板统一按 4,194,304 B（4 MiB，`ct_16m_ota4m_v1`）计算，不再分列 factory 槽位**。严禁使用新容量重算覆盖历史版本行 |
| 占 Flash | N ÷ 16,777,216。只计算本镜像对板载 Flash 的占用 |
| 程序 B、静态 RAM B | 用 xtensa-esp-elf-size -A 读取相配的 ELF，按 ESP32 Arduino 3.3.12 的 platform.txt 中 recipe.size.regex 和 recipe.size.regex.data 分别求和，与同次构建摘要核对 |
| 占 RAM 预算、占片内 SRAM | 静态 RAM 字节数 R 分别除以 boards.txt 的 esp32s3.upload.maximum_data_size（327,680）和物理 SRAM（524,288）。均不能表示运行时剩余堆 |

[微雪规格](https://docs.waveshare.net/ESP32-S3-RLCD-4.2/)为 16 MiB Flash、512 KiB SRAM、8 MiB PSRAM。程序统计值与实际写入长度不同。不能把运行时 PSRAM、任务栈或堆的未测值填成零。`CheckReleases` 复算文件长度、增量、占比、校验和、版本顺序、`build/README.md` 当前正式版标题，以及 `build/README.md` 与 `website/js/firmware.js` 审核清单的一致性；历史 ELF 不随固件发布，故不能独立还原历史程序和静态 RAM 数值。
