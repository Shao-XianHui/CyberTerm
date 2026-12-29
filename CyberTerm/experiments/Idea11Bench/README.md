# Idea11Bench — IDEA-11（SCP 100 MiB 流式传输与 USB MSC 隔离交换空间）实验探针

本目录为独立硬件实验固件，不混入正式 CyberTerm 构建（遵守 `docs/REPOSITORY_STRUCTURE.md`）。

## 用途

在微雪 ESP32-S3-RLCD-4.2（Mono）上以相同 FQBN（`USBMode=default,CDCOnBoot=cdc`）独立验证：
- **M01–M02**：TinyUSB `CDC + MSC` 复合设备枚举、串口共存、1200 bps 烧录恢复；
- **M03–M05**：SD 卡内独立 FAT32 镜像（`/sd/cyberterm/.usb_exchange.img`）虚拟 U 盘、越界 LBA/长度拒绝、100 MiB 双向读写 SHA-256 校验、本地 `/usb` ↔ Host 自动移交与回收；
- **S01–S04**：流式 SFTP 上传/下载在 `4 / 8 / 16 / 32 KiB` 分块与 `1 / 2 / 4` 流水线深度下的 1 / 10 / 100 MiB 吞吐、耗时、SRAM/PSRAM/栈高水位及双端 SHA-256 验证。

## 串口命令（115200 8N1）

- `INFO` — 查询内存、栈余量、SD 容量与 USB/MSC 状态
- `MSC_INIT <sizeMB>` — 创建/挂载独立 FAT32 交换镜像（64..512 MiB）
- `MSC_HANDOFF` — 卸载本地 `/usb` 并移交 Host 挂载为标准 U 盘
- `MSC_RECLAIM` — 撤回介质并重新挂载本地 `/usb`、列出文件与 I/O 统计
- `MSC_BOUNDS` — 验证 LBA 越界与长度溢出拒绝
- `LOCAL_GEN <path> <sizeMB>` / `LOCAL_SHA <path>` — 生成确定性合成测试文件与 SHA-256 校验
- `WIFI_UP` — 读取 NVS 已存 Wi-Fi 连网（不打印任何凭据）
- `SCP_BENCH <up|down> <chunkKB> <pipe> <localPath> <remotePath>` — 执行流式 SFTP 基准测试并输出性能指标
- `REMOTE_CMD <cmd>` — 在 `Vimer` 远端执行校验/清理命令
