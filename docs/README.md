# CyberTerm 项目文档

**下一迭代（设计稿）**　[V1.9.6 知识精炼与发展规划](V1.9.6详细设计.md) · 知识完整性审计、独立评审与中期路线图；正式固件仍为 V1.9.5。

**当前正式版**　[V1.9.5 语义精炼与本地命令历史](V1.9.5.md) · [实机验收](V1.9.5实机验收.md) · [详细设计](V1.9.5详细设计.md) · [交互审计](V1.9.5交互审计.md) · [命令兼容矩阵](V1.9.5命令兼容矩阵.md) · [应用固件](../build/CyberTerm-V1.9.5.bin)

**功能设计与评审**　[DSL 优先审查原则](../AGENTS.md) · [功能设计模板](功能设计模板.md) · [本地交互设计原则](../skills/cyberterm/references/interaction.md) · [现有能力审查与 :set 用法](DSL能力审查.md)

**历史版本**　[V1.9.4 连接能力精炼与静态特性裁剪](V1.9.4.md) · [能力审计与命令清单](V1.9.4能力审计与命令清单.md) · [命令兼容矩阵](V1.9.4命令兼容矩阵.md) · [V1.9.3 对象目录、计数定位与原子备份](V1.9.3.md) · [V1.9.3 命令兼容矩阵](V1.9.3命令兼容矩阵.md)

**当前迭代**　[V1.9.2 统一 Vi 交互](V1.9.2.md) · [三层设备标识](设备标识.md) · [界面语言](国际化.md) · [V1.9.1 加密版本化配置备份与恢复](V1.9.1.md) · [V1.8 多 SSH 会话管理](V1.8.md) · [V1.6 持续命令模式与 PC PIN 登录](V1.6.md) · [V1.5 SD 卡与 PC 键盘交互规划](V1.5.md) · [V1.4 核心重构](V1.4.md) · [V1.3 迭代计划](V1.3.md) · [V1.2 迭代计划](V1.2.md) · [V1.1 优化计划](V1.1.md) · [新开发者入门](../CONTRIBUTING.md) · [已发布镜像](../build/README.md)

[V1.0 操作指南](独立联网终端.md) · TTY 与 SSH、F12 菜单、自动联网、账号管理和实机验收

[固件开发](../CyberTerm/README.md) · [开发与实机工具](../CyberTerm/tools/README.md) · [Codex 技能](../skills/cyberterm/SKILL.md) · [PowerShell 入口](../cyberterm.ps1)

[黑白屏实机联调通过 · 登录、交互式 top 与两帧实拍](verification/README.md)

**当前开发入口**　[独立串口终端固件、构建和验收](../CyberTerm/firmware/README.md) · [X5 登录配置](../CyberTerm/host/x5/) · [K99 蓝牙验证](../CyberTerm/experiments/K99Probe/README.md)

当前实现将终端模拟、键盘输入和显示移至微雪黑白屏，X5 使用系统自带的 agetty。旧的 X5Mini 位图桥接保留作对照。下方策划文档记录早期规划。

复古的界面，未来的智能。用键盘和一块反射屏，连接本地 Linux、远程主机和未来的云端开发任务。

[开发环境与硬件验证清单](开发环境.md) · 黑白屏与 Dell KB216 为已验证组合，新增微雪三色全反射屏和 MCHOSE K99 蓝牙键盘。

| 文档 | 可编辑版 | 阅读版 |
|---|---|---|
| 产品策划书 | [Markdown](产品策划书.md) | [PDF](产品策划书.pdf) |
| 技术开发路线图 | [Markdown](技术开发路线图.md) | [PDF](技术开发路线图.pdf) |

**阅读顺序**　先读 V1.0 操作指南和[验收记录](verification/README.md)，再按 V1.1 计划选择任务。下方原型资料和早期路线图供追溯设计决策。

**文档与软件分别编号。** 0.2 是本轮策划文档版次。路线图中的软件版本和假期窗口是规划目标。固件版本与资源用量见[跨版本对照表](../build/README.md)。

**原型索引。** [X5 参考实现](../RDK-X5-RLCD-Terminal/README.md) · [字符与位图对比](../RDK-X5-RLCD-Terminal/第二阶段测试报告.md) · [局部刷新](../RDK-X5-RLCD-Terminal/第三阶段测试报告.md) · [top 实拍](../.cyberterm/RDK-X5-RLCD-Terminal/captures/09-top-b.jpg)

Markdown 为维护源。[PDF 生成脚本](render_docs.py) 从所在目录读取两份 Markdown 并在同一目录输出 PDF。上述实测引用按本地工作区相对路径组织，单独分享时优先使用两份 PDF。对外发布前须改写本地链接，并用脱敏后的证据代替私人实验资料。
