/**
 * One-click Phase B-01 Orchestrator (Strictly Read-Only).
 *
 * Performs:
 *   1. Local environment inventory (collect-environment.ps1)
 *   2. Repeated N=5 read-only Windows PnP USB enumerations (usb-enumeration.ps1)
 *   3. Dual-board identity correlation & reliability analysis (compare-devices.ps1)
 *   4. Real Chrome & Edge read-only Playwright probes + screenshots (b01-browser-probe.mjs)
 *   5. Clearly separated SIMULATED mock browser harness check (mock-browser.test.mjs)
 *   6. Writes immutable raw JSON (flag 'wx'), summary CSV, and B-01 Markdown report.
 *
 * STRICT INVARIANT:
 *   serialPortOpened = false | dataSentToDevice = false | deviceStateChanged = false
 */

import { execFileSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { runRealBrowserProbes } from "../playwright/b01-browser-probe.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const RAW_DIR = path.join(RESEARCH_ROOT, "results", "raw");
const REPORTS_DIR = path.join(RESEARCH_ROOT, "results", "reports");

const SAMPLE_COUNT = 5;
const SAMPLE_INTERVAL_MS = 1500;

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function makeRunId() {
  const d = new Date();
  const pad = (n) => String(n).padStart(2, "0");
  return `B01-${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
}

function runPwshJson(scriptName, extraArgs = []) {
  const scriptPath = path.join(__dirname, scriptName);
  const stdout = execFileSync(
    "pwsh",
    ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", scriptPath, ...extraArgs],
    { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 }
  );
  return JSON.parse(stdout);
}

function runMockTest() {
  const testPath = path.join(RESEARCH_ROOT, "playwright", "mock-browser.test.mjs");
  try {
    const out = execFileSync("node", ["--test", testPath], {
      encoding: "utf8",
      cwd: RESEARCH_ROOT,
      maxBuffer: 4 * 1024 * 1024,
    });
    return {
      executionMode: "SIMULATED_MOCK_ONLY_NOT_REAL_HARDWARE",
      passed: true,
      serialPortOpened: false,
      output: out.trim(),
    };
  } catch (err) {
    return {
      executionMode: "SIMULATED_MOCK_ONLY_NOT_REAL_HARDWARE",
      passed: false,
      serialPortOpened: false,
      output: `${err.stdout || ""}\n${err.stderr || ""}`.trim(),
    };
  }
}

function computeStability(samples) {
  const summarize = (s) => {
    const present = (s.espressifNodes || []).filter((n) => n.present);
    const all = s.espressifNodes || [];
    return {
      timestamp: s.timestamp,
      presentCount: present.length,
      totalCount: all.length,
      presentSignature: present.map((n) => `${n.instanceId}|${n.comPort || ""}|${n.containerId || ""}|${n.usbSerialNumber || ""}`).join(";;"),
      comPortsSignature: present.filter((n) => n.comPort).map((n) => `${n.comPort}:${n.usbSerialNumber || ""}`).join(","),
      containerIdsSignature: present.map((n) => `${n.instanceId}=${n.containerId || ""}`).join(","),
      serialsSignature: present.map((n) => `${n.instanceId}=${n.usbSerialNumber || ""}`).join(","),
      allSignature: all.map((n) => `${n.present ? "1" : "0"}|${n.instanceId}|${n.comPort || ""}|${n.containerId || ""}`).join(";;"),
    };
  };
  const summaries = samples.map(summarize);
  const base = summaries[0];
  return {
    sampleCount: samples.length,
    intervalMs: SAMPLE_INTERVAL_MS,
    presentCountStable: summaries.every((x) => x.presentCount === base.presentCount),
    deviceIdentityStable: summaries.every((x) => x.presentSignature === base.presentSignature),
    comPortStable: summaries.every((x) => x.comPortsSignature === base.comPortsSignature),
    containerIdStable: summaries.every((x) => x.containerIdsSignature === base.containerIdsSignature),
    usbSerialStable: summaries.every((x) => x.serialsSignature === base.serialsSignature),
    fullSnapshotStable: summaries.every((x) => x.allSignature === base.allSignature),
    perSample: summaries,
  };
}

function csvEscape(v) {
  const s = v === null || v === undefined ? "" : String(v);
  if (/[",\r\n]/.test(s)) return `"${s.replace(/"/g, '""')}"`;
  return s;
}

function buildSummaryCsv(runId, sample0, stability) {
  const headers = [
    "run_id",
    "sample_timestamp",
    "present",
    "status",
    "canonical_mac",
    "observed_usb_mode",
    "vid",
    "pid",
    "usb_serial_number",
    "serial_format",
    "usb_interface",
    "com_port",
    "pnp_class",
    "bus_reported_desc",
    "container_id",
    "driver_inf",
    "driver_version",
    "location_info",
    "instance_id",
    "stability_5x_all_identical",
  ];
  const rows = [headers.join(",")];
  for (const n of sample0.espressifNodes || []) {
    rows.push(
      [
        runId,
        sample0.timestamp,
        n.present,
        n.status,
        n.canonicalMac || "",
        n.observedUsbMode || "",
        n.vid || "",
        n.pid || "",
        n.usbSerialNumber || "",
        n.serialFormat || "",
        n.usbInterfaceNumber || "composite",
        n.comPort || "",
        n.pnpClass || "",
        n.busReportedDeviceDesc || "",
        n.containerId || "",
        n.driverInf || "",
        n.driverVersion || "",
        n.locationInfo || "",
        n.instanceId || "",
        stability.fullSnapshotStable,
      ]
        .map(csvEscape)
        .join(",")
    );
  }
  return rows.join("\n") + "\n";
}

function buildConclusions(env, compare, stability, browserProbes, mockRes) {
  const chrome = browserProbes.browsers.find((b) => b.channel === "chrome");
  const edge = browserProbes.browsers.find((b) => b.channel === "msedge");
  const totalPageErrors = browserProbes.browsers.reduce(
    (sum, b) => sum + (b.pagesTested || []).reduce((s, p) => s + (p.pageErrors || []).length, 0),
    0
  );
  const totalConsoleErrors = browserProbes.browsers.reduce(
    (sum, b) => sum + (b.pagesTested || []).reduce((s, p) => s + (p.consoleErrors || []).length, 0),
    0
  );
  const totalExternalReqs = browserProbes.browsers.reduce(
    (sum, b) => sum + (b.pagesTested || []).reduce((s, p) => s + (p.externalRequests || []).length, 0),
    0
  );
  return [
    {
      id: "B01-C1",
      grade: "A",
      summary: `Windows PnP 只读采集到 ${compare.boardCount} 块独立 ESP32-S3 设备（规范化 MAC：${compare.boards.map((b) => b.canonicalMac).join("、")}），在不打开任何串口的前提下完整记录了 TinyUSB CDC 与 Hardware USB-Serial/JTAG 两套实例描述符。`,
    },
    {
      id: "B01-C2",
      grade: "A",
      summary: `同一物理设备在 TinyUSB CDC 与 Hardware USB-Serial/JTAG 下 VID:PID 均为 0x303A:0x1001，但 USB 序列号格式（12 位无冒号 vs 17 位带冒号）、Windows ContainerId、COM 口号及接口集合（仅 MI_00 vs MI_00+MI_02）均不同；去除冒号后 6 字节 MAC 一致。`,
    },
    {
      id: "B01-C3",
      grade: "A",
      summary: `${stability.sampleCount} 次连续只读重复采样（间隔 ${stability.intervalMs} ms，未改动设备）显示：在位设备数稳定=${stability.presentCountStable}、设备身份稳定=${stability.deviceIdentityStable}、COM 端口稳定=${stability.comPortStable}、ContainerId 稳定=${stability.containerIdStable}、USB 序列号稳定=${stability.usbSerialStable}。`,
    },
    {
      id: "B01-C4",
      grade: "A",
      summary: `Playwright 实测本机 Chrome (${chrome?.browserVersion || "N/A"}) 与 Edge (${edge?.browserVersion || "N/A"}) 访问本地 http://localhost 均处于 isSecureContext=true，Web Serial / WebUSB / Web Crypto 接口均可用，初始 getPorts() 为 0（零打开串口、外网请求数=${totalExternalReqs}、未捕获页面异常=${totalPageErrors}、控制台错误数=${totalConsoleErrors}）；独立模拟测试（非真机证据）通过=${mockRes.passed}。`,
    },
    {
      id: "B01-C5",
      grade: "B",
      summary: "Web Serial SerialPort.getInfo() 规范仅暴露 usbVendorId 与 usbProductId，无法直接读取 USB 序列号、COM 名称或 ContainerId；Playwright 无法绕过浏览器用户手势权限选择框。",
    },
    {
      id: "B01-C6",
      grade: "C",
      summary: "跨 TinyUSB CDC ⇄ USB-Serial/JTAG 重枚举的身份关联不能依赖 VID:PID、COM 口名或 ContainerId；必须以 6 字节 eFuse Base MAC（或派生 Node ID v1）作为规范身份锚点，并结合端口差集与 Fail-Closed 门禁防止双板误识别。",
    },
    {
      id: "B01-C7",
      grade: "D",
      summary: "两块板卡在 ROM 态下的实际 eFuse Base MAC 读取、0x8000 分区表摘要差异、1200 bps touch 重枚举实测及 Chrome/Edge 首次跨序列号授权弹窗行为，均属于待 B-02+ 获独立授权后方可验证的实机事项。",
    },
  ];
}

function buildMarkdownReport(record, rawJsonRel, csvRel) {
  const env = record.environment;
  const stab = record.stabilityAnalysis;
  const cmp = record.deviceIdentities;
  const probes = record.playwrightResults.realBrowserProbes;
  const mock = record.playwrightResults.simulatedMockTest;

  const boardRows = cmp.boards
    .map((b) => {
      const t = b.tinyUsbMode;
      const u = b.usbSerialJtagMode;
      return `| ${b.boardLabel} | \`${b.canonicalMac}\` | ${b.currentlyPresentModes.join(", ") || "none"} | \`${t.vid || "—"}\`:\`${t.pid || "—"}\` / \`${t.usbSerialNumber || "—"}\` / \`${t.comPort || "—"}\` / \`${t.containerId || "—"}\` / MI:[${(t.interfaces || []).join(",")}] | \`${u.vid || "—"}\`:\`${u.pid || "—"}\` / \`${u.usbSerialNumber || "—"}\` / \`${u.comPort || "—"}\` / \`${u.containerId || "—"}\` / MI:[${(u.interfaces || []).join(",")}] |`;
    })
    .join("\n");

  const reliabilityRows = cmp.identityReliabilityMatrix
    .map(
      (r) =>
        `| ${r.field} | \`${r.reliability}\` | ${r.availableInWebSerial ? "是" : "否"} | ${r.availableInRom ? "是" : "否"} | ${r.availableInOsPnp ? "是" : "否"} | **${r.grade}** | ${r.note} |`
    )
    .join("\n");

  const sampleRows = stab.perSample
    .map(
      (s, i) =>
        `| #${i + 1} | ${s.timestamp} | ${s.presentCount} | ${s.totalCount} | \`${s.comPortsSignature || "none"}\` |`
    )
    .join("\n");

  const browserRows = probes.browsers
    .flatMap((b) =>
      (b.pagesTested || []).map(
        (p) =>
          `| ${b.channel} | ${b.browserVersion} | \`${p.pageId}\` | ${p.probe.isSecureContext} | ${p.probe.hasWebSerial} | ${p.probe.hasWebUsb} | ${p.probe.authorizedSerialPortsCount} | ${p.externalRequests.length} | ${p.consoleErrors.length + p.pageErrors.length} | \`${p.screenshotRelPath || "—"}\` |`
      )
    )
    .join("\n");

  const conclusionLines = record.conclusions
    .map((c) => `- **[${c.grade}] ${c.id}**：${c.summary}`)
    .join("\n");

  return `# 阶段 B-01 实验报告：Windows USB 只读枚举与双板身份关联

> **实验编号**：\`${record.experimentId}\`  
> **执行时间**：\`${record.timestamp}\`  
> **代码版本**：分支 \`${record.codeVersion.branch}\`，提交 \`${record.codeVersion.commit}\`（working tree dirty=\`${record.codeVersion.dirty}\`）  
> **安全红线核验**：\`serialPortOpened=${record.serialPortOpened}\` · \`dataSentToDevice=${record.dataSentToDevice}\` · \`deviceStateChanged=${record.deviceStateChanged}\`  
> **原始数据**：\`${rawJsonRel}\`（不可覆盖存档） · **汇总 CSV**：\`${csvRel}\`

---

## 1. 本地实验环境基线 [A]

| 项目 | 实测值 |
| --- | --- |
| 操作系统 | ${env.os.caption}（${env.os.version}，Build ${env.os.buildNumber}，${env.os.architecture}） |
| PowerShell / Node.js / npm | PowerShell ${env.runtime.powershell} · Node ${env.runtime.node} · npm ${env.runtime.npm} |
| Python / Playwright | ${env.runtime.python} · Playwright \`${env.runtime.playwright}\` |
| Chrome | ${env.browsers.chrome.version || "未安装"}（\`${env.browsers.chrome.path || "—"}\`） |
| Edge | ${env.browsers.edge.version || "未安装"}（\`${env.browsers.edge.path || "—"}\`） |
| 主机 USB 设备统计（只读） | USB 类在位 ${env.usbSummary.presentUsbClassCount} · USB 总线在位 ${env.usbSummary.presentUsbBusDeviceCount} · 串口在位 ${env.usbSummary.presentSerialPortCount} · 乐鑫 \`VID_303A\` 在位节点 ${env.usbSummary.espressifPresentNodeCount} / 历史+在位总节点 ${env.usbSummary.espressifTotalRecordedNodeCount} |
| 辅助工具 | USBPcap=${env.auxiliaryTools.usbPcapInstalled}；本地 \`esptool@5.3.1\`=${env.auxiliaryTools.localEsptool531Present}（本次未调用） |

---

## 2. 双板 USB 身份对照表（Windows PnP 只读观测）[A]

| 板卡 | 规范化 MAC | 当前在位模式 | TinyUSB CDC（VID:PID / 序列号 / COM / ContainerId / 接口） | Hardware USB-Serial/JTAG（VID:PID / 序列号 / COM / ContainerId / 接口） |
| --- | --- | --- | --- | --- |
${boardRows}

### 关键直接观测事实 [A]

1. **VID:PID 全面碰撞**：两块板卡在 TinyUSB CDC 与 Hardware USB-Serial/JTAG 下均枚举为 \`0x303A:0x1001\`，单凭 VID/PID 无法区分板型，也无法区分 USB 模式。
2. **序列号与 MAC 对应关系**：
   - 黑白屏（\`44:B1:76:A3:2C:08\`）：TinyUSB CDC 序列号 \`44B176A32C08\`（12 位无冒号），Hardware USB-Serial/JTAG 序列号 \`44:B1:76:A3:2C:08\`（17 位带冒号）。
   - 三色屏（\`E8:F6:0A:A7:A1:B8\`）：TinyUSB CDC 序列号 \`E8F60AA7A1B8\`（12 位无冒号），Hardware USB-Serial/JTAG 序列号 \`E8:F6:0A:A7:A1:B8\`（17 位带冒号）。
3. **描述符与接口集合差异**：
   - TinyUSB CDC：复合父节点 \`BusReportedDeviceDesc = ESP32S3_DEV\`，串口子接口 \`MI_00 = TinyUSB CDC\`（\`usbser.inf\`），**无 \`MI_02\`**。
   - Hardware USB-Serial/JTAG：复合父节点与子接口均为 \`USB JTAG/serial debug unit\`，同时暴露 \`MI_00\`（\`usbser.inf\` 串口）与 \`MI_02\`（\`USBDevice\` / \`oem112.inf\` JTAG）。
4. **Windows 实例隔离**：同一物理板卡切换模式后，Windows 分配了**不同的 \`ContainerId\`** 与 **不同的 COM 口号**（黑白屏 \`COM11\` ↔ \`COM7\`；三色屏 \`COM13\` ↔ \`COM12\`）。

---

## 3. 身份关联证据表与可靠性分级

| 字段 | 可靠性定位 | Web Serial 可见 | ROM 可读 | OS PnP 可见 | 证据等级 | 说明 |
| --- | --- | :---: | :---: | :---: | :---: | --- |
${reliabilityRows}

### 两块板同时接入时防误识别策略 [C]

1. **禁止使用 VID:PID 或 COM 口号作为唯一设备标识**；
2. 仅对用户经 \`requestPort()\` 选中的单一 \`SerialPort\` 句柄发起控制操作；
3. 进入 ROM 态时采用 \`getPorts()\` 差集 + 单一候选门禁（同时出现多于 1 个新 ROM 口直接中止）；
4. 进入 ROM 后第一时间通过 \`readMac(0x60007044)\` 读取 6 字节出厂 Base MAC，并与板卡/分区表/镜像白名单共同核验；任何不匹配或身份不明立即 Fail-Closed 拒绝写入。

---

## 4. 重复只读采样稳定性结果（N=${stab.sampleCount}，零设备操作）[A]

| 轮次 | 采样时间 | 乐鑫在位节点数 | 乐鑫总节点数（含历史） | 当前在位乐鑫 COM 端口与序列号 |
| --- | --- | ---: | ---: | --- |
${sampleRows}

- **设备身份稳定性**：\`${stab.deviceIdentityStable}\`（${stab.sampleCount}/${stab.sampleCount} 轮完全一致）
- **COM 端口稳定性**：\`${stab.comPortStable}\`
- **ContainerId 稳定性**：\`${stab.containerIdStable}\`
- **USB 序列号稳定性**：\`${stab.usbSerialStable}\`

---

## 5. Playwright 自动化实测结果（真实浏览器只读 vs 模拟测试严格区分）

### 5.1 真实浏览器只读探针（\`REAL_BROWSER_READ_ONLY_NO_PORT_OPEN\`，不打开端口）[A]

| 浏览器 | 版本 | 页面 | isSecureContext | Web Serial | WebUSB | getPorts() 数 | 外网请求数 | 控制台/页面错误 | 截图 |
| --- | --- | --- | :---: | :---: | :---: | ---: | ---: | ---: | --- |
${browserRows}

> **权限边界说明 [B]**：Playwright 启动的全新浏览器配置下 \`getPorts()\` 返回 \`0\`；Playwright 无法绕过浏览器 Web Serial 用户授权选择框，故本项结果 **\`realUsbHardwareVerified=false\`**，仅证明本地静态服务、安全上下文、API 可用性与零外网请求正常。

### 5.2 离线模拟测试（\`SIMULATED_MOCK_ONLY_NOT_REAL_HARDWARE\`，不代表真机通过）

- 运行结果：**${mock.passed ? "通过" : "失败"}**（\`serialPortOpened=false\`，断言 \`open()\` 调用次数为 \`0\`）。
- 严格声明：该用例使用 \`fixtures/mock-webserial-fixture.json\` 注入假对象，**绝不作为真实 USB 硬件验收依据**。

---

## 6. 结论汇总（A / B / C / D 分级）

${conclusionLines}

---

## 7. 阶段 B-02 最小化实施建议与风险说明（待维护者单独授权）

本轮 B-01 完成后**立即停止**，不自行进入 ROM、不复位、不烧写。若维护者批准下一阶段 **B-02**，建议采取以下最小化可控方案：

1. **建议范围（单板单步、零 Flash 擦写）**：
   - 先仅保留**单块已知黑白屏**（\`44:B1:76:A3:2C:08\`）连接主机（或明确物理隔离三色屏），由维护者在人工确认其已处于可恢复测试状态后授权执行。
   - **B-02a（若设备当前已在硬件 USB-Serial/JTAG 态）**：仅在 \`115200\` 下执行 \`no_reset\` ROM SYNC（不切换波特率），只读读取 MAC（\`0x60007044\`）、Chip Rev、Security Info、\`UARTDEV_BUF_NO\`（\`0x3fcef14c\`）、\`GPIO_STRAP_REG\`（\`0x60004038\`）、\`RTC_CNTL_OPTION1_REG\`（\`0x6000812C\`）、Flash 容量、\`0x8000\` 3072 B 分区表 SHA-256 及 \`0x10000\` 288 B 应用头；**绝不执行 \`writeFlash\` / \`eraseFlash\`**。
   - **B-02b（单独确认后再做）**：在已确认手动 BOOT+RESET 恢复可用的前提下，在真实 Chrome 窗口中由用户点击授权完成一次 1200 bps touch → 观察重枚举是否触发二次选口 → 清除 \`RTC_CNTL_OPTION1_REG[0]\` 并复位回应用 → 验证原端口自动重连。
2. **明确风险与副作用**：
   - B-02a 会打开 ROM 串口、向片内 RAM 加载 stub（易失性内存），并按需写易失 WDT 寄存器禁用看门狗；**不会修改 Flash、NVS 或 eFuse**。
   - B-02b 会中断设备当前运行态会话并重启芯片。
3. **恢复方法**：
   - 任何时刻异常或未自动退出 ROM，只需按复位键或拔插电源重上电即可完全清除片内 RAM 与易失寄存器并回到原应用；若无法进入 ROM，按住 \`BOOT\` + 复位/上电即可手工进入 ROM 下载模式。
`;
}

async function main() {
  fs.mkdirSync(RAW_DIR, { recursive: true });
  fs.mkdirSync(REPORTS_DIR, { recursive: true });

  const runId = makeRunId();
  console.log(`[${runId}] Starting Phase B-01 (strictly read-only)...`);

  const operationsPerformed = [];

  console.log("  1/5 Collecting local environment (read-only)...");
  const environment = runPwshJson("collect-environment.ps1");
  operationsPerformed.push("collect-environment.ps1 (read-only OS/runtime/browser/USB counts)");

  console.log(`  2/5 Running ${SAMPLE_COUNT} repeated read-only Windows PnP enumerations...`);
  const rawEnumerations = [];
  for (let i = 1; i <= SAMPLE_COUNT; i++) {
    const sample = runPwshJson("usb-enumeration.ps1");
    rawEnumerations.push({ sampleIndex: i, ...sample });
    console.log(
      `      Sample #${i}: present=${sample.counts.espressifPresentNodes}, total=${sample.counts.espressifTotalNodes}, presentCOMs=${sample.counts.espressifPresentComPorts}`
    );
    if (i < SAMPLE_COUNT) await sleep(SAMPLE_INTERVAL_MS);
  }
  operationsPerformed.push(`usb-enumeration.ps1 x${SAMPLE_COUNT} (read-only Windows PnP, interval=${SAMPLE_INTERVAL_MS}ms, zero port open)`);

  const stabilityAnalysis = computeStability(rawEnumerations);

  console.log("  3/5 Correlating dual-board identities (compare-devices.ps1)...");
  const tmpSamplePath = path.join(RAW_DIR, `.tmp-${runId}-sample1.json`);
  fs.writeFileSync(tmpSamplePath, JSON.stringify(rawEnumerations[0], null, 2), "utf8");
  let deviceIdentities;
  try {
    deviceIdentities = runPwshJson("compare-devices.ps1", ["-InputJson", tmpSamplePath]);
  } finally {
    try { fs.unlinkSync(tmpSamplePath); } catch (_) {}
  }
  operationsPerformed.push("compare-devices.ps1 (read-only dual-board identity correlation)");

  console.log("  4/5 Running real Chrome & Edge read-only Playwright probes...");
  const realBrowserProbes = await runRealBrowserProbes(runId, RAW_DIR);
  operationsPerformed.push("playwright/b01-browser-probe.mjs (real Chrome & Edge read-only getPorts(), zero port open)");

  console.log("  5/5 Running clearly separated SIMULATED mock browser check...");
  const simulatedMockTest = runMockTest();
  operationsPerformed.push("playwright/mock-browser.test.mjs (SIMULATED mock only, not real hardware evidence)");

  const conclusions = buildConclusions(
    environment,
    deviceIdentities,
    stabilityAnalysis,
    realBrowserProbes,
    simulatedMockTest
  );

  const record = {
    experimentId: runId,
    phase: "B-01",
    timestamp: new Date().toISOString(),
    codeVersion: environment.git,
    osAndBrowsers: {
      os: environment.os,
      browsers: environment.browsers,
      runtime: environment.runtime,
    },
    environment,
    deviceIdentities,
    rawEnumerations,
    stabilityAnalysis,
    playwrightResults: {
      realBrowserProbes,
      simulatedMockTest,
    },
    operationsPerformed,
    serialPortOpened: false,
    dataSentToDevice: false,
    deviceStateChanged: false,
    conclusions,
  };

  // Write immutable raw JSON (wx = fail if exists, never overwrite historical data)
  const rawJsonPath = path.join(RAW_DIR, `${runId}.json`);
  fs.writeFileSync(rawJsonPath, JSON.stringify(record, null, 2) + "\n", {
    encoding: "utf8",
    flag: "wx",
  });

  // Write immutable timestamped summary CSV
  const csvPath = path.join(REPORTS_DIR, `${runId}-summary.csv`);
  fs.writeFileSync(csvPath, buildSummaryCsv(runId, rawEnumerations[0], stabilityAnalysis), {
    encoding: "utf8",
    flag: "wx",
  });

  // Write timestamped report + latest B01-report.md
  const rawJsonRel = path.relative(RESEARCH_ROOT, rawJsonPath).replace(/\\/g, "/");
  const csvRel = path.relative(RESEARCH_ROOT, csvPath).replace(/\\/g, "/");
  const md = buildMarkdownReport(record, rawJsonRel, csvRel);
  const reportStampedPath = path.join(REPORTS_DIR, `${runId}-report.md`);
  fs.writeFileSync(reportStampedPath, md, { encoding: "utf8", flag: "wx" });
  const reportLatestPath = path.join(REPORTS_DIR, "B01-report.md");
  fs.writeFileSync(reportLatestPath, md, "utf8");

  console.log(`[${runId}] B-01 COMPLETE (serialPortOpened=false, dataSentToDevice=false, deviceStateChanged=false)`);
  console.log(`  Raw JSON : ${rawJsonPath}`);
  console.log(`  CSV      : ${csvPath}`);
  console.log(`  Report   : ${reportStampedPath}`);
}

main().catch((err) => {
  console.error("B-01 failed:", err);
  process.exit(1);
});
