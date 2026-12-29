/**
 * Local loopback archival server for Phase B-02a real-hardware Chrome/Edge Web Serial experiment.
 *
 * - Serves website/ statically over http://localhost:<port>/ (Secure Context for Web Serial).
 * - Captures read-only Windows PnP state before and after the browser experiment.
 * - Accepts POST /api/b02a-result from /research/b02a/index.html and writes immutable raw JSON,
 *   CSV summary, communication log, and B-02a Markdown report under website/research/results/.
 * - NEVER opens any serial port itself.
 */

import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const WEBSITE_ROOT = path.resolve(RESEARCH_ROOT, "..");
const RAW_DIR = path.join(RESEARCH_ROOT, "results", "raw");
const REPORTS_DIR = path.join(RESEARCH_ROOT, "results", "reports");

const PORT = Number(process.env.B02A_PORT || 18732);

const MIME = Object.freeze({
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".mjs": "text/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".png": "image/png",
  ".svg": "image/svg+xml",
  ".md": "text/markdown; charset=utf-8",
});

function makeRunId() {
  const d = new Date();
  const pad = (n) => String(n).padStart(2, "0");
  return `B02a-${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}-${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}`;
}

function runPwshJson(scriptName) {
  const scriptPath = path.join(__dirname, scriptName);
  const out = execFileSync(
    "pwsh",
    ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", scriptPath],
    { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 }
  );
  return JSON.parse(out);
}

function csvEscape(v) {
  const s = v === null || v === undefined ? "" : String(v);
  if (/[",\r\n]/.test(s)) return `"${s.replace(/"/g, '""')}"`;
  return s;
}

function buildStepsCsv(runId, steps) {
  const headers = [
    "run_id",
    "step_id",
    "name",
    "ok",
    "duration_ms",
    "retried",
    "usb_disconnected",
    "uses_ram_stub",
    "request_summary",
    "response_summary",
    "side_effect",
    "error",
  ];
  const rows = [headers.join(",")];
  for (const s of steps || []) {
    rows.push(
      [
        runId,
        s.stepId,
        s.name,
        s.ok,
        s.durationMs ?? "",
        s.retried,
        s.usbDisconnected,
        s.usesRamStub,
        s.requestSummary,
        s.responseSummary,
        s.sideEffect,
        s.error || "",
      ]
        .map(csvEscape)
        .join(",")
    );
  }
  return rows.join("\n") + "\n";
}

function buildB02aMarkdown(fullRecord, relPaths) {
  const b = fullRecord.browserExperiment;
  const env = fullRecord.environment;
  const preNodes = (fullRecord.pnpBefore?.espressifNodes || []).filter((n) => n.present);
  const postNodes = (fullRecord.pnpAfter?.espressifNodes || []).filter((n) => n.present);

  const stepRows = (b.steps || [])
    .map(
      (s) =>
        `| \`${s.stepId}\` | ${s.name} | ${s.ok ? "**成功**" : "**失败**"} | ${s.durationMs ?? "—"} ms | ${s.retried ? "是" : "否"} / ${s.usbDisconnected ? "是" : "否"} | ${s.usesRamStub ? "是" : "否"} | ${s.responseSummary || s.error || "—"} | ${s.sideEffect} |`
    )
    .join("\n");

  const formatPnp = (nodes) =>
    nodes.length
      ? nodes.map((n) => `\`${n.comPort || n.usbInterfaceNumber || "composite"}\` (${n.usbSerialNumber || "—"}, ${n.busReportedDeviceDesc || "—"})`).join("；")
      : "无在位乐鑫设备";

  return `# 阶段 B-02a 实验报告：ESP32-S3 ROM 下载模式只读体检

> **实验编号**：\`${fullRecord.experimentId}\`  
> **执行时间**：\`${fullRecord.timestamp}\`  
> **代码版本**：分支 \`${env.git.branch}\`，提交 \`${env.git.commit}\`  
> **安全审计**：\`flashWritten=${b.safetyAudit.flashWritten}\` · \`flashErased=${b.safetyAudit.flashErased}\` · \`efuseModified=${b.safetyAudit.efuseModified}\` · \`touch1200Executed=${b.safetyAudit.touch1200Executed}\` · \`dtrRtsResetExecuted=${b.safetyAudit.dtrRtsResetExecuted}\` · \`watchdogRegistersModified=${b.safetyAudit.watchdogRegistersModified}\` · \`ramStubUploaded=${b.safetyAudit.ramStubUploaded}\`  
> **原始数据**：\`${relPaths.rawJson}\` · **CSV**：\`${relPaths.csv}\` · **通信日志**：\`${relPaths.commLog}\`

---

## 1. 实验环境与实验前后设备状态对照 [A]

- **系统与浏览器**：${env.os.caption}（Build ${env.os.buildNumber}） · UA \`${b.browser.userAgent}\` · \`isSecureContext=${b.browser.isSecureContext}\`
- **授权串口信息（Web Serial）**：VID \`${b.portInfo?.vidHex || "—"}\` · PID \`${b.portInfo?.pidHex || "—"}\`
- **实验前 Windows PnP 在位乐鑫节点**：${formatPnp(preNodes)}
- **实验后（串口关闭、未复位）Windows PnP 在位乐鑫节点**：${formatPnp(postNodes)}
- **恢复到正常运行态确认**：待 B-02a-4 人工复位并经 Windows PnP 复测后追加记录 [D]。

---

## 2. 分步真实硬件实测结果（全部为真机实测，零模拟）[A]

| 步骤 | 项目 | 结果 | 耗时 | 重试 / 断线 | RAM Stub | 返回数据摘要 | 副作用说明 |
| --- | --- | :---: | ---: | :---: | :---: | --- | --- |
${stepRows}

- **总体判定**：\`allRequiredPassed=${b.allRequiredPassed}\`${b.fatalError ? ` · 失败原因：\`${b.fatalError}\`` : ""}

---

## 3. 结论分级与后续分析

- **[A] 真实硬件实测**：以上 12 步实测结果（含实际耗时、MAC、Chip Rev、Security Info、GPIO_STRAP、只读寄存器、Flash ID/容量、分区表 SHA-256 与应用头）均来自真实黑白屏 ESP32-S3-RLCD-4.2。
- **[B] 官方资料证实**：ESP32-S3 硬件 USB-Serial/JTAG ROM 模式下 \`UARTDEV_BUF_NO=3\`、基址寄存器映射见 Espressif ESP-IDF \`v5.4.1\` 头文件与 \`esptool@5.3.1\`。
- **[C] 源码与逻辑推断**：结合本轮 B-02a 与桌面 \`esptool@5.3.1\` 对照分析是否需要修改/封装 \`esptool-js\`（详见最终评审补充）。
- **[D] 尚未验证**：B-02a-4 人工复位恢复运行态验证、B-02b（1200 bps touch 自动进 ROM、跨序列号二次权限弹窗与退出 ROM 自动重连）以及三色屏实测均尚未执行，须另行授权。
`;
}

let preExperimentPnp = null;

const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || "/", `http://localhost:${PORT}`);

    if (req.method === "GET" && reqUrl.pathname === "/api/b02a-pnp") {
      const pnp = runPwshJson("usb-enumeration.ps1");
      preExperimentPnp = pnp;
      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify(pnp));
      return;
    }

    if (req.method === "POST" && reqUrl.pathname === "/api/b02a-result") {
      const chunks = [];
      for await (const chunk of req) chunks.push(chunk);
      const browserExperiment = JSON.parse(Buffer.concat(chunks).toString("utf8"));

      fs.mkdirSync(RAW_DIR, { recursive: true });
      fs.mkdirSync(REPORTS_DIR, { recursive: true });

      const runId = makeRunId();
      const environment = runPwshJson("collect-environment.ps1");
      const pnpAfter = runPwshJson("usb-enumeration.ps1");

      const fullRecord = {
        experimentId: runId,
        phase: "B-02a",
        timestamp: new Date().toISOString(),
        environment,
        pnpBefore: preExperimentPnp,
        pnpAfter,
        browserExperiment,
      };

      const rawJsonPath = path.join(RAW_DIR, `${runId}.json`);
      const commLogPath = path.join(RAW_DIR, `${runId}-comm.log`);
      const csvPath = path.join(REPORTS_DIR, `${runId}-summary.csv`);
      const reportPath = path.join(REPORTS_DIR, `${runId}-report.md`);
      const reportLatestPath = path.join(REPORTS_DIR, "B02a-report.md");

      fs.writeFileSync(rawJsonPath, JSON.stringify(fullRecord, null, 2) + "\n", { encoding: "utf8", flag: "wx" });
      const commText = [
        `# ${runId} Communication & Trace Log`,
        ...((browserExperiment.commLogLines || [])),
        "",
        "=== Transport Trace Tail ===",
        ...((browserExperiment.transportTraceTail || [])),
      ].join("\n") + "\n";
      fs.writeFileSync(commLogPath, commText, { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(csvPath, buildStepsCsv(runId, browserExperiment.steps), { encoding: "utf8", flag: "wx" });

      const relPaths = {
        rawJson: path.relative(RESEARCH_ROOT, rawJsonPath).replace(/\\/g, "/"),
        commLog: path.relative(RESEARCH_ROOT, commLogPath).replace(/\\/g, "/"),
        csv: path.relative(RESEARCH_ROOT, csvPath).replace(/\\/g, "/"),
      };
      const md = buildB02aMarkdown(fullRecord, relPaths);
      fs.writeFileSync(reportPath, md, { encoding: "utf8", flag: "wx" });
      fs.writeFileSync(reportLatestPath, md, "utf8");

      console.log(`[${runId}] Archived B-02a result:`);
      console.log(`  Raw JSON : ${rawJsonPath}`);
      console.log(`  Comm Log : ${commLogPath}`);
      console.log(`  CSV      : ${csvPath}`);
      console.log(`  Report   : ${reportPath}`);

      res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
      res.end(JSON.stringify({ runId, rawJsonPath, commLogPath, csvPath, reportPath }));
      return;
    }

    // Static file serving under website/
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
  console.log(`B-02a local research server listening on http://localhost:${PORT}/research/b02a/`);
});
