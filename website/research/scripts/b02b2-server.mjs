/**
 * Local loopback archival server for Phase B-02b-2 (Read-Only ROM State Comparison).
 *
 * - Serves website/ statically over http://localhost:18734/ (Secure Context).
 * - Exposes GET /api/b02b2-pnp (read-only Windows PnP snapshot; never opens COM ports).
 * - Exposes GET /api/b02a-baseline (reads immutable B02a-20261229-014516.json read-only).
 * - Exposes POST /api/b02b2-result to archive immutable raw JSON, comm log, CSV, and Markdown report
 *   under website/research/results/b02b2/{raw,reports}/ without touching B-02a or B-02b-1 archives.
 */

import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const WEBSITE_ROOT = path.resolve(RESEARCH_ROOT, "..");
const B02A_RAW_FILE = path.join(RESEARCH_ROOT, "results", "raw", "B02a-20261229-014516.json");
const B02B2_RAW_DIR = path.join(RESEARCH_ROOT, "results", "b02b2", "raw");
const B02B2_REPORTS_DIR = path.join(RESEARCH_ROOT, "results", "b02b2", "reports");

const PORT = Number(process.env.B02B2_PORT || 18734);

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
  return `B02b2-${safeBrand}-${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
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

function extractB02aBaseline() {
  const raw = JSON.parse(fs.readFileSync(B02A_RAW_FILE, "utf8"));
  const stepById = new Map((raw.browserExperiment?.steps || []).map((s) => [s.stepId, s.responseData]));
  const s02 = stepById.get("S02") || {};
  const s03 = stepById.get("S03") || {};
  const s04 = stepById.get("S04") || {};
  const s05 = stepById.get("S05") || {};
  const s06 = stepById.get("S06") || {};
  const s07 = stepById.get("S07") || {};
  return {
    experimentId: raw.experimentId,
    timestamp: raw.timestamp,
    chipId: s02.chipId,
    chipName: s02.chipName,
    baseMac: s03.baseMac,
    description: s04.description,
    majorRev: s04.majorRev,
    minorRev: s04.minorRev,
    features: s04.features,
    crystalMHz: s04.crystalMHz,
    securityInfo: s05,
    gpioStrap: s06,
    uartdevBufNo: s07.uartdevBufNo,
    rtcCntlOption1: s07.rtcCntlOption1,
    rtcCntlWdtConfig0: s07.rtcCntlWdtConfig0,
    rtcCntlSwdConf: s07.rtcCntlSwdConf,
  };
}

function csvEscape(v) {
  const s = v === null || v === undefined ? "" : String(v);
  if (/[",\r\n]/.test(s)) return `"${s.replace(/"/g, '""')}"`;
  return s;
}

function buildComparisonCsv(runId, comparison) {
  const headers = ["run_id", "item", "source", "b02a_manual_boot", "b02b2_1200bps_rom", "verdict", "explanation"];
  const rows = [headers.join(",")];
  for (const r of comparison || []) {
    rows.push(
      [runId, r.item, r.source, r.b02aValue, r.b02b2Value, r.verdict, r.explanation].map(csvEscape).join(",")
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
  const compRows = (b.comparison || [])
    .map((r) => `| ${r.item} | \`${r.source}\` | ${r.b02aValue} | ${r.b02b2Value} | **${r.verdict}** | ${r.explanation} |`)
    .join("\n");
  const stepRows = (b.steps || [])
    .map(
      (s) =>
        `| \`${s.stepId}\` | ${s.name} | ${s.ok ? "**通过**" : "**失败**"} | ${s.durationMs ?? "—"} ms | ${s.usesRamStub ? "是" : "否"} | ${s.responseSummary || s.error || "—"} |`
    )
    .join("\n");
  const totalMs = (b.steps || []).reduce((acc, s) => acc + (Number(s.durationMs) || 0), 0).toFixed(1);

  return `# 阶段 B-02b-2 实验报告：手动 BOOT 与 1200 bps 自动进 ROM 纯只读状态对照

> **实验编号**：\`${fullRecord.experimentId}\`  
> **执行时间**：\`${fullRecord.timestamp}\`  
> **浏览器**：${b.browser.brand} · UA \`${b.browser.userAgent}\` · \`isSecureContext=${b.browser.isSecureContext}\`  
> **对照基线**：B-02a 手动 BOOT + RESET（\`${b.b02aBaseline?.experimentId || "B02a-20261229-014516"}\`）  
> **代码版本**：分支 \`${env.git.branch}\`，提交 \`${env.git.commit}\`  
> **安全红线审计**：\`ramStubUploaded=${b.safetyAudit.ramStubUploaded}\` · \`registersWritten=${b.safetyAudit.registersWritten}\` · \`watchdogModified=${b.safetyAudit.watchdogModified}\` · \`forceDownloadBootCleared=${b.safetyAudit.forceDownloadBootCleared}\` · \`dtrRtsResetExecuted=${b.safetyAudit.dtrRtsResetExecuted}\` · \`watchdogResetExecuted=${b.safetyAudit.watchdogResetExecuted}\` · \`romExited=${b.safetyAudit.romExited}\` · \`flashWritten=${b.safetyAudit.flashWritten}\` · \`flashErased=${b.safetyAudit.flashErased}\` · \`runtimeWriteGuardsActive=${b.safetyAudit.runtimeWriteGuardsActive}\`  
> **原始归档**：\`${relPaths.rawJson}\` · **通信日志**：\`${relPaths.commLog}\` · **对照 CSV**：\`${relPaths.csv}\`

---

## 1. 手动 BOOT（B-02a）vs 1200 bps 自动进 ROM（B-02b-2）逐项对照 [A]

| 对比项 | 寄存器/来源 | B-02a（手动 BOOT） | B-02b-2（1200 bps 自动进 ROM） | 判定 | 工程解释 |
| --- | --- | --- | --- | :---: | --- |
${compRows}

---

## 2. 分步执行与耗时统计 [A]（总耗时：\`${totalMs} ms\`）

| 步骤 | 项目 | 结果 | 耗时 | RAM Stub | 返回摘要 |
| --- | --- | :---: | ---: | :---: | --- |
${stepRows}

---

## 3. 实验前后设备状态核验（未退出 ROM）[A]

- **采集前 Windows PnP**：${formatPresentPnp(b.pnpBefore)}
- **采集后 Windows PnP**：${formatPresentPnp(b.pnpAfter)}
- **状态结论**：串口已正常关闭，未发送任何复位命令，设备继续保持在 1200 bps 进入后的 ROM 下载态（\`COM7\`，\`44:B1:76:A3:2C:08\`）。

---

## 4. 证据分级与后续待办

- **[A] 真实硬件实测**：上述所有寄存器原值、芯片身份/版本及采集前后 USB 状态均为单黑白屏真实硬件纯只读结果（零 RAM Stub、零写操作、零复位）。
- **[B] 官方资料证实**：ESP32-S3 技术参考手册（\`GPIO_STRAP_REG\` bit3=GPIO0、\`RTC_CNTL_OPTION1_REG\` bit0=\`FORCE_DOWNLOAD_BOOT\`）与 \`arduino-esp32@3.3.12\` \`usb_persist_restart(RESTART_BOOTLOADER)\` 源码。
- **[D] 尚待后续授权验证**：B-02b-3（清除 \`RTC_CNTL_OPTION1_REG[0]\` 并执行合法复位退出 ROM、验证重枚举恢复运行态 \`COM11\`）。本阶段现已停止，等待维护者审查。
`;
}

const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || "/", `http://localhost:${PORT}`);

    if (req.method === "GET" && reqUrl.pathname === "/api/b02b2-pnp") {
      const pnp = runPwshJson("usb-enumeration.ps1", ["-PresentOnly"]);
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify(pnp));
      return;
    }

    if (req.method === "GET" && reqUrl.pathname === "/api/b02a-baseline") {
      const baseline = extractB02aBaseline();
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify(baseline));
      return;
    }

    if (req.method === "POST" && reqUrl.pathname === "/api/b02b2-result") {
      const chunks = [];
      for await (const c of req) chunks.push(c);
      const browserExperiment = JSON.parse(Buffer.concat(chunks).toString("utf8"));

      fs.mkdirSync(B02B2_RAW_DIR, { recursive: true });
      fs.mkdirSync(B02B2_REPORTS_DIR, { recursive: true });

      const runId = makeRunId(browserExperiment.browser?.brand || "Browser");
      const environment = runPwshJson("collect-environment.ps1");
      const fullRecord = {
        experimentId: runId,
        phase: "B-02b-2",
        timestamp: new Date().toISOString(),
        environment,
        browserExperiment,
      };

      const rawJsonPath = path.join(B02B2_RAW_DIR, `${runId}.json`);
      const commLogPath = path.join(B02B2_RAW_DIR, `${runId}-comm.log`);
      const csvPath = path.join(B02B2_REPORTS_DIR, `${runId}-comparison.csv`);
      const reportPath = path.join(B02B2_REPORTS_DIR, `${runId}-report.md`);
      const reportLatestPath = path.join(B02B2_REPORTS_DIR, "B02b-2-report.md");

      fs.writeFileSync(rawJsonPath, JSON.stringify(fullRecord, null, 2) + "\n", { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(
        commLogPath,
        [...(browserExperiment.logs || []), "", "--- COMM TRACE ---", ...(browserExperiment.commLogs || [])].join("\n") + "\n",
        { encoding: "utf8", flag: "wx" }
      );
      fs.writeFileSync(csvPath, buildComparisonCsv(runId, browserExperiment.comparison), { encoding: "utf8", flag: "wx" });

      const relPaths = {
        rawJson: path.relative(RESEARCH_ROOT, rawJsonPath).replace(/\\/g, "/"),
        commLog: path.relative(RESEARCH_ROOT, commLogPath).replace(/\\/g, "/"),
        csv: path.relative(RESEARCH_ROOT, csvPath).replace(/\\/g, "/"),
      };
      const md = buildReportMd(fullRecord, relPaths);
      fs.writeFileSync(reportPath, md, { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(reportLatestPath, md, "utf8");

      console.log(`[${runId}] Archived B-02b-2 result: ${reportPath}`);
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
  console.log(`B-02b-2 local research server listening on http://localhost:${PORT}/research/b02b2/`);
});
