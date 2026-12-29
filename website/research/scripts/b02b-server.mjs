/**
 * Local loopback archival server for Phase B-02b-1 (1200 bps touch & USB re-enumeration study).
 *
 * - Serves website/ statically over http://localhost:18733/ (Secure Context).
 * - Exposes GET /api/b02b-pnp (read-only Windows PnP snapshot; never opens any COM port).
 * - Exposes POST /api/b02b-result to archive immutable raw JSON, event log, CSV, and Markdown report
 *   under website/research/results/b02b/{raw,reports}/.
 */

import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const WEBSITE_ROOT = path.resolve(RESEARCH_ROOT, "..");
const B02B_RAW_DIR = path.join(RESEARCH_ROOT, "results", "b02b", "raw");
const B02B_REPORTS_DIR = path.join(RESEARCH_ROOT, "results", "b02b", "reports");

const PORT = Number(process.env.B02B_PORT || 18733);

const MIME = Object.freeze({
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".mjs": "text/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".png": "image/png",
  ".md": "text/markdown; charset=utf-8",
});

function makeRunId(brand = "Browser") {
  const d = new Date();
  const pad = (n) => String(n).padStart(2, "0");
  const safeBrand = String(brand).replace(/[^a-zA-Z0-9_-]/g, "");
  return `B02b1-${safeBrand}-${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
}

function runPwshJson(scriptName, extraArgs = []) {
  const scriptPath = path.join(__dirname, scriptName);
  const out = execFileSync(
    "pwsh",
    ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", scriptPath, ...extraArgs],
    { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 }
  );
  return JSON.parse(out);
}

function csvEscape(v) {
  const s = v === null || v === undefined ? "" : String(v);
  if (/[",\r\n]/.test(s)) return `"${s.replace(/"/g, '""')}"`;
  return s;
}

function buildStagesCsv(runId, browserBrand, stages) {
  const headers = ["run_id", "browser", "stage_id", "name", "at_rel_ms", "duration_ms", "ok", "detail"];
  const rows = [headers.join(",")];
  for (const s of stages || []) {
    rows.push(
      [runId, browserBrand, s.stageId, s.name, s.atRelMs, s.durationMs ?? "", s.ok, s.detail]
        .map(csvEscape)
        .join(",")
    );
  }
  return rows.join("\n") + "\n";
}

function formatPresentPnp(pnp) {
  if (!pnp || !pnp.espressifNodes) return "无快照";
  const present = pnp.espressifNodes.filter((n) => n.present);
  if (!present.length) return "无在位乐鑫设备";
  return present
    .map(
      (n) =>
        `\`${n.comPort || n.usbInterfaceNumber || "composite"}\` (${n.vid}:${n.pid}, serial=\`${n.usbSerialNumber || "-"}\`, mode=\`${n.observedUsbMode}\`, ContainerId=\`${n.containerId || "-"}\`)`
    )
    .join("；");
}

function buildReportMd(fullRecord, relPaths) {
  const b = fullRecord.browserExperiment;
  const env = fullRecord.environment;
  const stageRows = (b.stages || [])
    .map(
      (s) =>
        `| \`${s.stageId}\` | ${s.name} | ${s.atRelMs} ms | ${s.durationMs ?? "—"} ms | ${s.ok ? "**通过**" : "**否/未自动达成**"} | ${s.detail} |`
    )
    .join("\n");

  const eventRows = (b.serialEvents || [])
    .map(
      (e) =>
        `| ${e.atRelMs} ms | \`${e.event}\` | \`${e.port.tag}\` | ${e.isAppPortObj ? "是" : "否"} | ${e.timestamp} |`
    )
    .join("\n") || "| — | 无事件 | — | — | — |";

  const lastPostPnp = (b.postTouchPnpSamples || [])[b.postTouchPnpSamples.length - 1] || null;

  return `# 阶段 B-02b-1 实验报告：1200 bps touch 与 USB 重枚举实测（${b.browser.brand}）

> **实验编号**：\`${fullRecord.experimentId}\`  
> **执行时间**：\`${fullRecord.timestamp}\`  
> **浏览器**：${b.browser.brand} · UA \`${b.browser.userAgent}\` · \`isSecureContext=${b.browser.isSecureContext}\`  
> **代码版本**：分支 \`${env.git.branch}\`，提交 \`${env.git.commit}\`  
> **安全红线审计**：\`flashWritten=${b.safetyAudit.flashWritten}\` · \`flashErased=${b.safetyAudit.flashErased}\` · \`registersWritten=${b.safetyAudit.registersWritten}\` · \`watchdogModified=${b.safetyAudit.watchdogModified}\` · \`forceDownloadBootCleared=${b.safetyAudit.forceDownloadBootCleared}\` · \`dtrRtsResetExecuted=${b.safetyAudit.dtrRtsResetExecuted}\` · \`romExitResetExecuted=${b.safetyAudit.romExitResetExecuted}\` · \`ramStubUploaded=${b.safetyAudit.ramStubUploaded}\` · \`dataBytesSentToRunningApp=${b.safetyAudit.dataBytesSentToRunningApp}\`  
> **原始归档**：\`${relPaths.rawJson}\` · **CSV**：\`${relPaths.csv}\` · **事件日志**：\`${relPaths.eventLog}\`

---

## 1. 核心观察结果总表 [A]

| 观察项 | 真实硬件实测结果 |
| --- | --- |
| 实验前 Windows PnP 状态 | ${formatPresentPnp(b.preTouchPnp)} |
| 1200 bps touch 后 Windows PnP 状态（~4 s） | ${formatPresentPnp(lastPostPnp)} |
| 只读 ROM SYNC 后 Windows PnP 状态 | ${formatPresentPnp(b.postSyncPnp)} |
| Web Serial \`disconnect\` 观测时间 | ${b.disconnectObservedMs != null ? `${b.disconnectObservedMs} ms` : "未触发"} |
| Web Serial 自动 \`connect\` 观测时间 | ${b.autoConnectObservedMs != null ? `${b.autoConnectObservedMs} ms` : "未自动触发"} |
| ROM 端口获取方式 | \`${b.romPortSource || "未获得"}\`（与原运行态 \`SerialPort\` 是否同一对象：\`${b.romPortSameObjectAsAppPort}\`） |
| **浏览器是否要求二次人工授权** | **\`${b.browserRequiredReauth}\`** |
| 只读 ROM SYNC 与 Base MAC 关联 | ${b.romSyncResult ? (b.romSyncResult.ok ? `成功 · Chip ID=${b.romSyncResult.chipId} (${b.romSyncResult.chipName}) · MAC=\`${b.romSyncResult.baseMac}\` · 目标匹配=\`${b.romSyncResult.matchesTargetMonochrome}\` (${b.romSyncResult.durationMs} ms)` : `失败: ${b.romSyncResult.error}`) : "未执行"} |

---

## 2. 分阶段耗时与操作序列 [A]

| 阶段 | 项目 | 相对时刻 | 耗时 | 结果 | 详情 |
| --- | --- | ---: | ---: | :---: | --- |
${stageRows}

---

## 3. Web Serial 浏览器事件记录 [A]

| 相对时刻 | 事件 | 端口对象 | 是否原运行态对象 | 时间戳 |
| ---: | --- | --- | :---: | --- |
${eventRows}

---

## 4. 证据分级与后续待办

- **[A] 真实硬件实测**：上述 1200 bps touch 触发、Windows 重枚举变化、浏览器权限边界（\`browserRequiredReauth=${b.browserRequiredReauth}\`）及只读 ROM SYNC / Base MAC 关联结果均为真实黑白屏实测证据。
- **[B] 官方资料证实**：\`arduino-esp32@3.3.12\` \`USBCDC::_onLineCoding(1200)\` → \`usb_persist_restart(RESTART_BOOTLOADER)\` → \`usb_switch_to_cdc_jtag()\` + \`RTC_CNTL_OPTION1_REG[0]=1\` + \`esp_restart()\`。
- **[D] 尚待后续授权验证**：B-02b-2（只读对照 1200 bps 进 ROM 后的 \`GPIO_STRAP_REG\` / \`RTC_CNTL_OPTION1_REG\` / \`WDTCONFIG0\` / \`UARTDEV_BUF_NO\`）与 B-02b-3（清除 \`FORCE_DOWNLOAD_BOOT\` 与退出 ROM 复位恢复 \`COM11\`）。本阶段现已停止。
`;
}

const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || "/", `http://localhost:${PORT}`);

    if (req.method === "GET" && reqUrl.pathname === "/api/b02b-pnp") {
      const pnp = runPwshJson("usb-enumeration.ps1", ["-PresentOnly"]);
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify(pnp));
      return;
    }

    if (req.method === "POST" && reqUrl.pathname === "/api/b02b-result") {
      const chunks = [];
      for await (const c of req) chunks.push(c);
      const browserExperiment = JSON.parse(Buffer.concat(chunks).toString("utf8"));

      fs.mkdirSync(B02B_RAW_DIR, { recursive: true });
      fs.mkdirSync(B02B_REPORTS_DIR, { recursive: true });

      const runId = makeRunId(browserExperiment.browser?.brand || "Browser");
      const environment = runPwshJson("collect-environment.ps1");
      const fullRecord = {
        experimentId: runId,
        phase: "B-02b-1",
        timestamp: new Date().toISOString(),
        environment,
        browserExperiment,
      };

      const rawJsonPath = path.join(B02B_RAW_DIR, `${runId}.json`);
      const eventLogPath = path.join(B02B_RAW_DIR, `${runId}-events.log`);
      const csvPath = path.join(B02B_REPORTS_DIR, `${runId}-summary.csv`);
      const reportPath = path.join(B02B_REPORTS_DIR, `${runId}-report.md`);
      const reportLatestPath = path.join(B02B_REPORTS_DIR, "B02b-1-report.md");

      fs.writeFileSync(rawJsonPath, JSON.stringify(fullRecord, null, 2) + "\n", { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(eventLogPath, (browserExperiment.logs || []).join("\n") + "\n", { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(
        csvPath,
        buildStagesCsv(runId, browserExperiment.browser?.brand || "", browserExperiment.stages),
        { encoding: "utf8", flag: "wx" }
      );

      const relPaths = {
        rawJson: path.relative(RESEARCH_ROOT, rawJsonPath).replace(/\\/g, "/"),
        eventLog: path.relative(RESEARCH_ROOT, eventLogPath).replace(/\\/g, "/"),
        csv: path.relative(RESEARCH_ROOT, csvPath).replace(/\\/g, "/"),
      };
      const md = buildReportMd(fullRecord, relPaths);
      fs.writeFileSync(reportPath, md, { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(reportLatestPath, md, "utf8");

      console.log(`[${runId}] Archived B-02b-1 result: ${reportPath}`);
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify({ runId, rawJsonPath, eventLogPath, csvPath, reportPath }));
      return;
    }

    let rel = decodeURIComponent(reqUrl.pathname);
    if (rel.endsWith("/")) rel += "index.html";
    const safePath = path.resolve(WEBSITE_ROOT, "." + rel);
    if (!safePath.startsWith(WEBSITE_ROOT)) {
      res.writeHead(403);
      res.end("Forbidden");
      return;
    }
    if (!fs.existsSync(safePath) || !fs.statSync(safePath).isFile()) {
      res.writeHead(404);
      res.end("Not Found");
      return;
    }
    const ext = path.extname(safePath).toLowerCase();
    res.writeHead(200, {
      "Content-Type": MIME[ext] || "application/octet-stream",
      "Cache-Control": "no-store",
      "X-Content-Type-Options": "nosniff",
    });
    fs.createReadStream(safePath).pipe(res);
  } catch (err) {
    res.writeHead(500, { "Content-Type": "text/plain; charset=utf-8" });
    res.end(String(err && err.message ? err.message : err));
  }
});

server.listen(PORT, "127.0.0.1", () => {
  console.log(`B-02b local research server listening on http://localhost:${PORT}/research/b02b/`);
});
