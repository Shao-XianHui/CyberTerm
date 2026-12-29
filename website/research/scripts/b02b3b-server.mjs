/**
 * Local loopback archival server for Phase B-02b-3b (Independent RTS HardReset & RTC WDT Reset).
 *
 * - Serves website/ statically over http://localhost:18736/ (Secure Context).
 * - Exposes GET /api/b02b3b-pnp (read-only Windows PnP snapshot; never opens COM ports).
 * - Exposes POST /api/b02b3b-result to archive immutable raw JSON, comm log, CSV, and Markdown report
 *   under website/research/results/b02b3b/{raw,reports}/ without touching prior archives.
 */

import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const WEBSITE_ROOT = path.resolve(RESEARCH_ROOT, "..");
const RAW_DIR = path.join(RESEARCH_ROOT, "results", "b02b3b", "raw");
const REPORTS_DIR = path.join(RESEARCH_ROOT, "results", "b02b3b", "reports");

const PORT = Number(process.env.B02B3B_PORT || 18736);

const MIME = Object.freeze({
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".mjs": "text/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".png": "image/png",
  ".md": "text/markdown; charset=utf-8",
});

function makeRunId(phase = "B02b3b", brand = "Browser") {
  const d = new Date();
  const pad = (n) => String(n).padStart(2, "0");
  const safePhase = String(phase).replace(/[^a-zA-Z0-9]/g, "");
  const safeBrand = String(brand).replace(/[^a-zA-Z0-9_-]/g, "");
  return `${safePhase}-${safeBrand}-${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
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

function buildStagesCsv(runId, phase, stages) {
  const headers = ["run_id", "phase", "stage_id", "name", "ok", "at_rel_ms", "duration_ms", "detail"];
  const rows = [headers.join(",")];
  for (const s of stages || []) {
    rows.push([runId, phase, s.stageId, s.name, s.ok, s.atRelMs, s.durationMs ?? "", s.detail].map(csvEscape).join(","));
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
        `\`${n.comPort || n.usbInterfaceNumber || "composite"}\` (${n.vid}:${n.pid}, serial=\`${n.usbSerialNumber || "-"}\`, mode=\`${n.observedUsbMode}\`, ContainerId=\`${n.containerId || "-"}\`, loc=\`${n.locationInfo || "-"}\`)`
    )
    .join("；");
}

function buildReportMd(fullRecord, relPaths) {
  const b = fullRecord.browserExperiment;
  const env = fullRecord.environment;
  const stageRows = (b.stages || [])
    .map(
      (s) =>
        `| \`${s.stageId}\` | ${s.name} | **${s.ok ? "PASS" : "FAIL"}** | ${s.atRelMs} ms | ${s.durationMs ?? "—"} ms | ${String(s.detail || "—").replace(/\|/g, "；")} |`
    )
    .join("\n");
  const writeRows = (b.writeAuditLog || [])
    .map(
      (w) =>
        `| #${w.index} | \`${w.registerName}\` | \`${w.addressHex}\` | \`${w.beforeHex}\` | \`${w.valueHex}\` | \`${w.maskHex}\` | ${w.reason} |`
    )
    .join("\n") || "| — | 无写入 | — | — | — | — | — |";

  return `# 阶段 ${b.phase} 实验报告：${b.modeTitle}

> **实验编号**：\`${fullRecord.experimentId}\`  
> **执行时间**：\`${fullRecord.timestamp}\`  
> **浏览器**：${b.browser.brand} · UA \`${b.browser.userAgent}\` · \`isSecureContext=${b.browser.isSecureContext}\`  
> **代码版本**：分支 \`${env.git.branch}\`，提交 \`${env.git.commit}\`  
> **安全边界审计**：\`onlyAuthorizedResetPathExecuted=${b.safetyAudit.onlyAuthorizedResetPathExecuted}\` · \`rtsSignalsBlocked=${b.safetyAudit.rtsSignalsBlocked}\` · \`wdtWritesBlocked=${b.safetyAudit.wdtWritesBlocked}\` · \`flashWritten=${b.safetyAudit.flashWritten}\` · \`flashErased=${b.safetyAudit.flashErased}\` · \`efuseModified=${b.safetyAudit.efuseModified}\` · \`ramStubUploaded=${b.safetyAudit.ramStubUploaded}\` · \`autoRetryResetExecuted=${b.safetyAudit.autoRetryResetExecuted}\`  
> **原始归档**：\`${relPaths.rawJson}\` · **通信日志**：\`${relPaths.commLog}\` · **CSV**：\`${relPaths.csv}\`

---

## 1. 关键指标与状态转换总表 [A]

| 观测项 | 实测结果 |
| --- | --- |
| 初始运行态 Windows PnP | ${formatPresentPnp(b.pnpInitialApp)} |
| 1200 bps 进入 ROM 后 PnP | ${formatPresentPnp(b.pnpAfterTouchRom)} |
| 复位后恢复态 Windows PnP | ${formatPresentPnp(b.pnpAfterResetApp)} |
| ROM 芯片身份与 Base MAC | ${b.identity ? `Chip ID=${b.identity.chipId} (${b.identity.chipName}), MAC=\`${b.identity.baseMac}\`` : "未完成"} |
| 清除前 / 清除后 \`OPTION1\` | \`${b.regsBeforeClear?.option1?.rawHex || "-"}\` → \`${b.regsAfterClear?.option1?.rawHex || "-"}\` |
| 清除前 / 清除后 \`GPIO_STRAP\` | \`${b.regsBeforeClear?.gpioStrap?.rawHex || "-"}\` → \`${b.regsAfterClear?.gpioStrap?.rawHex || "-"}\` |
| **保持串口打开期间观测到硬件断开** | **\`${b.disconnectedWhilePortStillOpen}\`**（距复位触发 **\`${b.timing.resetToDisconnectMs ?? "未触发"} ms\`**） |
| Web Serial \`appPort\` 自动 \`connect\` 事件耗时 | ${b.timing.resetToAppConnectEventMs != null ? `\`${b.timing.resetToAppConnectEventMs} ms\`` : "未自动触发（待查 PnP）"} |
| Windows PnP 观测到 \`COM11 (tinyusb_cdc)\` 耗时 | ${b.timing.resetToAppPnpObservedMs != null ? `\`${b.timing.resetToAppPnpObservedMs} ms\`（含 PnP 查询耗时）` : "未恢复"} |
| 浏览器 ROM 阶段是否要求二次授权 | \`${b.browserRequiredReauthForRom}\` |
| 维护者目视确认屏幕显示 CyberTerm | **待维护者回复确认** |

---

## 2. 寄存器写入完整审计表 [A]

| 序号 | 寄存器 | 地址 | 写前原值 | 写入值 | 掩码 (mask) | 操作原因 |
| :---: | --- | --- | --- | --- | --- | --- |
${writeRows}

---

## 3. 分阶段执行与耗时 [A]

| 阶段 | 项目 | 结果 | 相对时刻 | 耗时 | 详情 |
| --- | --- | :---: | ---: | ---: | --- |
${stageRows}
`;
}

const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || "/", `http://localhost:${PORT}`);

    if (req.method === "GET" && reqUrl.pathname === "/api/b02b3b-pnp") {
      const pnp = runPwshJson("usb-enumeration.ps1", ["-PresentOnly"]);
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify(pnp));
      return;
    }

    if (req.method === "POST" && reqUrl.pathname === "/api/b02b3b-result") {
      const chunks = [];
      for await (const c of req) chunks.push(c);
      const browserExperiment = JSON.parse(Buffer.concat(chunks).toString("utf8"));

      fs.mkdirSync(RAW_DIR, { recursive: true });
      fs.mkdirSync(REPORTS_DIR, { recursive: true });

      const runId = makeRunId(browserExperiment.phase || "B02b3b", browserExperiment.browser?.brand || "Browser");
      const environment = runPwshJson("collect-environment.ps1");
      const fullRecord = {
        experimentId: runId,
        phase: browserExperiment.phase || "B-02b-3b",
        timestamp: new Date().toISOString(),
        environment,
        browserExperiment,
      };

      const rawJsonPath = path.join(RAW_DIR, `${runId}.json`);
      const commLogPath = path.join(RAW_DIR, `${runId}-comm.log`);
      const csvPath = path.join(REPORTS_DIR, `${runId}-stages.csv`);
      const reportPath = path.join(REPORTS_DIR, `${runId}-report.md`);

      fs.writeFileSync(rawJsonPath, JSON.stringify(fullRecord, null, 2) + "\n", { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(
        commLogPath,
        [...(browserExperiment.logs || []), "", "--- COMM TRACE ---", ...(browserExperiment.commLogs || [])].join("\n") + "\n",
        { encoding: "utf8", flag: "wx" }
      );
      fs.writeFileSync(csvPath, buildStagesCsv(runId, fullRecord.phase, browserExperiment.stages), {
        encoding: "utf8",
        flag: "wx",
      });

      const relPaths = {
        rawJson: path.relative(RESEARCH_ROOT, rawJsonPath).replace(/\\/g, "/"),
        commLog: path.relative(RESEARCH_ROOT, commLogPath).replace(/\\/g, "/"),
        csv: path.relative(RESEARCH_ROOT, csvPath).replace(/\\/g, "/"),
      };
      const md = buildReportMd(fullRecord, relPaths);
      fs.writeFileSync(reportPath, md, { encoding: "utf8", flag: "wx" });

      console.log(`[${runId}] Archived ${fullRecord.phase} result: ${reportPath}`);
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify({ runId, rawJsonPath, commLogPath, csvPath, reportPath }));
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
  console.log(`B-02b-3b local research server listening on http://localhost:${PORT}/research/b02b3b/?mode=rts and ?mode=wdt`);
});
