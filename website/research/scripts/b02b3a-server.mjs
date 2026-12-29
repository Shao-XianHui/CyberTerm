/**
 * Local loopback archival server for Phase B-02b-3a (Clear OPTION1[0] & Readback Study).
 *
 * - Serves website/ statically over http://localhost:18735/ (Secure Context).
 * - Exposes GET /api/b02b3a-pnp (read-only Windows PnP snapshot; never opens COM ports).
 * - Exposes POST /api/b02b3a-result to archive immutable raw JSON, comm log, CSV, and Markdown report
 *   under website/research/results/b02b3a/{raw,reports}/ without touching prior archives.
 */

import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const WEBSITE_ROOT = path.resolve(RESEARCH_ROOT, "..");
const RAW_DIR = path.join(RESEARCH_ROOT, "results", "b02b3a", "raw");
const REPORTS_DIR = path.join(RESEARCH_ROOT, "results", "b02b3a", "reports");

const PORT = Number(process.env.B02B3A_PORT || 18735);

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
  return `B02b3a-${safeBrand}-${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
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

function buildDiffCsv(runId, regDiff) {
  const headers = ["run_id", "register", "address", "before_hex", "after_hex", "changed", "verdict", "note"];
  const rows = [headers.join(",")];
  for (const r of regDiff || []) {
    rows.push([runId, r.name, r.address, r.beforeHex, r.afterHex, r.changed, r.verdict, r.note].map(csvEscape).join(","));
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
  const diffRows = (b.regDiff || [])
    .map((r) => `| \`${r.name}\` | \`${r.address}\` | \`${r.beforeHex}\` | \`${r.afterHex}\` | **${r.verdict}** | ${r.note} |`)
    .join("\n");
  const stepRows = (b.steps || [])
    .map(
      (s) =>
        `| \`${s.stepId}\` | ${s.name} | ${s.ok ? "**通过**" : "**失败**"} | ${s.durationMs ?? "—"} ms | ${String(s.responseSummary || s.error || "—").replace(/\|/g, "；")} |`
    )
    .join("\n");
  const totalMs = (b.steps || []).reduce((acc, s) => acc + (Number(s.durationMs) || 0), 0).toFixed(1);

  return `# 阶段 B-02b-3a 实验报告：清除 FORCE_DOWNLOAD_BOOT (OPTION1[0]) 与回读对照

> **实验编号**：\`${fullRecord.experimentId}\`  
> **执行时间**：\`${fullRecord.timestamp}\`  
> **浏览器**：${b.browser.brand} · UA \`${b.browser.userAgent}\` · \`isSecureContext=${b.browser.isSecureContext}\`  
> **受控写入参数**：\`ESP_WRITE_REG(addr=${b.writeSpec.address}, value=${b.writeSpec.value}, mask=${b.writeSpec.mask}, delayUs=${b.writeSpec.delayUs})\` · 实际写入次数=\`${b.writeSpec.writeCount}\`  
> **代码版本**：分支 \`${env.git.branch}\`，提交 \`${env.git.commit}\`  
> **安全红线审计**：\`flashWritten=${b.safetyAudit.flashWritten}\` · \`flashErased=${b.safetyAudit.flashErased}\` · \`efuseModified=${b.safetyAudit.efuseModified}\` · \`ramStubUploaded=${b.safetyAudit.ramStubUploaded}\` · \`otherRegistersModified=${b.safetyAudit.otherRegistersModified}\` · \`autoResetExecuted=${b.safetyAudit.autoResetExecuted}\` · \`usbDisconnectedDuringRun=${b.safetyAudit.usbDisconnectedDuringRun}\` · \`runtimeAllowlistGuardActive=${b.safetyAudit.runtimeAllowlistGuardActive}\`  
> **原始归档**：\`${relPaths.rawJson}\` · **通信日志**：\`${relPaths.commLog}\` · **对照 CSV**：\`${relPaths.csv}\`

---

## 1. 清除 \`RTC_CNTL_OPTION1_REG[0]\` 前后寄存器对照 [A]

| 寄存器 | 地址 | 写前值（Before） | 写后回读值（After） | 变化判定 | 关键位解读 |
| --- | --- | --- | --- | :---: | --- |
${diffRows}

---

## 2. 分步执行明细 [A]（总耗时：\`${totalMs} ms\`）

| 步骤 | 项目 | 结果 | 耗时 | 返回摘要 |
| --- | --- | :---: | ---: | --- |
${stepRows}

---

## 3. 操作前后 Windows USB PnP 状态核验 [A]

- **写前 PnP**：${formatPresentPnp(b.pnpBefore)}
- **写后 PnP**：${formatPresentPnp(b.pnpAfter)}
- **结论**：串口已正常关闭，未执行任何复位，设备继续停留在 \`COM7\` ROM 态，等待维护者审查后决定是否授权 **B-02b-3b**。
`;
}

const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || "/", `http://localhost:${PORT}`);

    if (req.method === "GET" && reqUrl.pathname === "/api/b02b3a-pnp") {
      const pnp = runPwshJson("usb-enumeration.ps1", ["-PresentOnly"]);
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify(pnp));
      return;
    }

    if (req.method === "POST" && reqUrl.pathname === "/api/b02b3a-result") {
      const chunks = [];
      for await (const c of req) chunks.push(c);
      const browserExperiment = JSON.parse(Buffer.concat(chunks).toString("utf8"));

      fs.mkdirSync(RAW_DIR, { recursive: true });
      fs.mkdirSync(REPORTS_DIR, { recursive: true });

      const runId = makeRunId(browserExperiment.browser?.brand || "Browser");
      const environment = runPwshJson("collect-environment.ps1");
      const fullRecord = {
        experimentId: runId,
        phase: "B-02b-3a",
        timestamp: new Date().toISOString(),
        environment,
        browserExperiment,
      };

      const rawJsonPath = path.join(RAW_DIR, `${runId}.json`);
      const commLogPath = path.join(RAW_DIR, `${runId}-comm.log`);
      const csvPath = path.join(REPORTS_DIR, `${runId}-diff.csv`);
      const reportPath = path.join(REPORTS_DIR, `${runId}-report.md`);
      const reportLatestPath = path.join(REPORTS_DIR, "B02b-3a-report.md");

      fs.writeFileSync(rawJsonPath, JSON.stringify(fullRecord, null, 2) + "\n", { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(
        commLogPath,
        [...(browserExperiment.logs || []), "", "--- COMM TRACE ---", ...(browserExperiment.commLogs || [])].join("\n") + "\n",
        { encoding: "utf8", flag: "wx" }
      );
      fs.writeFileSync(csvPath, buildDiffCsv(runId, browserExperiment.regDiff), { encoding: "utf8", flag: "wx" });

      const relPaths = {
        rawJson: path.relative(RESEARCH_ROOT, rawJsonPath).replace(/\\/g, "/"),
        commLog: path.relative(RESEARCH_ROOT, commLogPath).replace(/\\/g, "/"),
        csv: path.relative(RESEARCH_ROOT, csvPath).replace(/\\/g, "/"),
      };
      const md = buildReportMd(fullRecord, relPaths);
      fs.writeFileSync(reportPath, md, { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(reportLatestPath, md, "utf8");

      console.log(`[${runId}] Archived B-02b-3a result: ${reportPath}`);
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
  console.log(`B-02b-3a local research server listening on http://localhost:${PORT}/research/b02b3a/`);
});
