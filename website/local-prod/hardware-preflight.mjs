#!/usr/bin/env node
/**
 * CyberTerm E4 Real Hardware Acceptance Preflight (READ-ONLY).
 *
 * Strictly read-only: NEVER opens any serial port, NEVER resets, NEVER erases or writes Flash.
 * Verifies:
 * 1. Windows PnP read-only presence of monochrome (44:B1:76:A3:2C:08) and tricolor (E8:F6:0A:A7:A1:B8).
 * 2. Official V2.2 dual-board firmware artifact presence & SHA-256 (never substitutes V1.9.5 or V2.1 as V2.2!).
 * 3. Local Production-like HTTPS server readiness.
 * Archives a structured preflight report under website/.local-prod/reports/.
 */

import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { RUNTIME_DIR } from "./server.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const WEBSITE_ROOT = path.resolve(__dirname, "..");
const REPO_ROOT = path.resolve(WEBSITE_ROOT, "..");
const USB_SCRIPT = path.join(WEBSITE_ROOT, "research", "scripts", "usb-enumeration.ps1");
const REPORTS_DIR = path.join(RUNTIME_DIR, "reports");

const TARGET_ARTIFACTS = Object.freeze({
  v22Mono: path.join(REPO_ROOT, "build", "CyberTerm-V2.2-Mono.bin"),
  v22Tricolor: path.join(REPO_ROOT, "build", "CyberTerm-V2.2-4.2C.bin"),
  v21Mono: path.join(REPO_ROOT, "build", "CyberTerm-V2.1-Mono.bin"),
  v21Tricolor: path.join(REPO_ROOT, "build", "CyberTerm-V2.1-4.2C.bin"),
});

const EXPECTED_BOARDS = Object.freeze({
  mono: {
    id: "rlcd42-mono",
    name: "ESP32-S3-RLCD-4.2 (Monochrome / Mono)",
    canonicalMac: "44b176a32c08",
    expectedPartitionSha256: "ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9",
  },
  tricolor: {
    id: "rlcd42-tricolor",
    name: "ESP32-S3-Touch-RLCD-4.2C (Tricolor / 4.2C)",
    canonicalMac: "e8f60aa7a1b8",
    expectedPartitionSha256: "4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9",
  },
});

function inspectArtifact(filePath) {
  if (!fs.existsSync(filePath)) {
    return { present: false, path: path.relative(REPO_ROOT, filePath).replace(/\\/g, "/"), size: 0, sha256: null };
  }
  const data = fs.readFileSync(filePath);
  return {
    present: true,
    path: path.relative(REPO_ROOT, filePath).replace(/\\/g, "/"),
    size: data.length,
    sha256: crypto.createHash("sha256").update(data).digest("hex"),
  };
}

function runReadOnlyUsbEnum() {
  if (process.platform !== "win32") {
    return { supported: false, note: "Windows PnP script requires Windows host." };
  }
  const res = spawnSync(
    "pwsh",
    ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", USB_SCRIPT],
    { encoding: "utf8", windowsHide: true }
  );
  if (res.status !== 0) {
    throw new Error(`usb-enumeration.ps1 failed: ${res.stderr || res.stdout}`);
  }
  return JSON.parse(res.stdout);
}

function summarizeBoard(enumData, boardSpec) {
  const nodes = (enumData.espressifNodes || []).filter((n) => n.canonicalMac === boardSpec.canonicalMac);
  const presentNodes = nodes.filter((n) => n.present);
  const presentCom = presentNodes.find((n) => n.comPort);
  return {
    boardId: boardSpec.id,
    name: boardSpec.name,
    canonicalMac: boardSpec.canonicalMac,
    expectedPartitionSha256: boardSpec.expectedPartitionSha256,
    present: presentNodes.length > 0,
    activeComPort: presentCom ? presentCom.comPort : null,
    activeUsbMode: presentCom ? presentCom.observedUsbMode : null,
    historicalComPorts: [...new Set(nodes.map((n) => n.comPort).filter(Boolean))],
  };
}

function main() {
  const enumData = runReadOnlyUsbEnum();
  const mono = summarizeBoard(enumData, EXPECTED_BOARDS.mono);
  const tricolor = summarizeBoard(enumData, EXPECTED_BOARDS.tricolor);

  const artifacts = {
    v22Mono: inspectArtifact(TARGET_ARTIFACTS.v22Mono),
    v22Tricolor: inspectArtifact(TARGET_ARTIFACTS.v22Tricolor),
    v21MonoInWorktree: inspectArtifact(TARGET_ARTIFACTS.v21Mono),
    v21TricolorInWorktree: inspectArtifact(TARGET_ARTIFACTS.v21Tricolor),
  };

  const stateFile = path.join(RUNTIME_DIR, "state.json");
  const localProdState = fs.existsSync(stateFile) ? JSON.parse(fs.readFileSync(stateFile, "utf8")) : null;

  const blockersMonoV22 = [];
  if (!artifacts.v22Mono.present) blockersMonoV22.push("MISSING_V2.2_MONO_BIN");
  if (!mono.present) blockersMonoV22.push("MONO_BOARD_OFFLINE");
  if (mono.present && tricolor.present) blockersMonoV22.push("BOTH_BOARDS_CONNECTED");

  const blockersTricolorV22 = [];
  if (!artifacts.v22Tricolor.present) blockersTricolorV22.push("MISSING_V2.2_4.2C_BIN");
  if (!tricolor.present) blockersTricolorV22.push("TRICOLOR_BOARD_OFFLINE");
  if (mono.present && tricolor.present) blockersTricolorV22.push("BOTH_BOARDS_CONNECTED");

  const report = {
    type: "REAL_HARDWARE_PREFLIGHT_READ_ONLY",
    targetFirmwareVersion: "V2.2",
    timestamp: new Date().toISOString(),
    serialPortOpened: false,
    flashWritten: false,
    flashErased: false,
    boards: { mono, tricolor },
    artifacts,
    localProdServer: localProdState ? { httpsUrl: localProdState.httpsUrl, pid: localProdState.pid } : null,
    readyForV22MonoE4: blockersMonoV22.length === 0,
    blockersMonoV22,
    readyForV22TricolorE4: blockersTricolorV22.length === 0,
    blockersTricolorV22,
    safetyNotice:
      "Never substitute V1.9.5 or V2.1 images as V2.2 acceptance artifacts. Real firmware flashing requires explicit human authorization and single-board isolation.",
  };

  fs.mkdirSync(REPORTS_DIR, { recursive: true });
  const ts = new Date().toISOString().replace(/[:.]/g, "-");
  const outPath = path.join(REPORTS_DIR, `hardware-preflight-${ts}.json`);
  fs.writeFileSync(outPath, JSON.stringify(report, null, 2) + "\n", "utf8");

  console.log("=== CyberTerm E4 Real Hardware Preflight (READ-ONLY · Target: V2.2) ===");
  console.log(`Monochrome (44:B1:76:A3:2C:08): ${mono.present ? `ONLINE (${mono.activeComPort} / ${mono.activeUsbMode})` : "OFFLINE (not connected)"}`);
  console.log(`Tricolor   (E8:F6:0A:A7:A1:B8): ${tricolor.present ? `ONLINE (${tricolor.activeComPort} / ${tricolor.activeUsbMode})` : "OFFLINE (isolated)"}`);
  console.log(`V2.2 Mono Binary:               ${artifacts.v22Mono.present ? `PRESENT (${artifacts.v22Mono.sha256})` : "MISSING (build/CyberTerm-V2.2-Mono.bin not found — DO NOT substitute older versions)"}`);
  console.log(`V2.2 4.2C Binary:               ${artifacts.v22Tricolor.present ? `PRESENT (${artifacts.v22Tricolor.sha256})` : "MISSING (build/CyberTerm-V2.2-4.2C.bin not found — DO NOT substitute older versions)"}`);
  console.log(`Local Prod HTTPS Server:        ${localProdState ? localProdState.httpsUrl : "NOT RUNNING (run: npm run local:start)"}`);
  console.log(`Ready for V2.2 Mono E4:         ${report.readyForV22MonoE4 ? "YES (pending human auth)" : `NO (${blockersMonoV22.join(", ")})`}`);
  console.log(`Ready for V2.2 4.2C E4:         ${report.readyForV22TricolorE4 ? "YES (pending human auth)" : `NO (${blockersTricolorV22.join(", ")})`}`);
  console.log(`Preflight archived:             ${outPath}`);

  if (!report.readyForV22MonoE4 && !report.readyForV22TricolorE4) {
    process.exit(2);
  }
}

main();
