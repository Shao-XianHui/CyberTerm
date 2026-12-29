#!/usr/bin/env node
/**
 * Local Production-like Environment Lifecycle CLI.
 *
 * Commands:
 *   start  [--http-port=8080] [--https-port=8443]
 *   stop
 *   status
 *   verify
 */

import fs from "node:fs";
import path from "node:path";
import http from "node:http";
import https from "node:https";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
import { RUNTIME_DIR, VIMER_HEADERS, PRODUCTION_WHITELIST } from "./server.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const SERVER_SCRIPT = path.join(__dirname, "server.mjs");
const STATE_FILE = path.join(RUNTIME_DIR, "state.json");
const LOG_FILE = path.join(RUNTIME_DIR, "server.log");

function isPidAlive(pid) {
  if (!pid || !Number.isInteger(pid)) return false;
  try {
    process.kill(pid, 0);
    return true;
  } catch {
    return false;
  }
}

function readState() {
  if (!fs.existsSync(STATE_FILE)) return null;
  try {
    return JSON.parse(fs.readFileSync(STATE_FILE, "utf8"));
  } catch {
    return null;
  }
}

function requestRaw(urlStr, method = "GET") {
  return new Promise((resolve, reject) => {
    const u = new URL(urlStr);
    const mod = u.protocol === "https:" ? https : http;
    const req = mod.request(
      u,
      {
        method,
        rejectUnauthorized: false,
        timeout: 4000,
      },
      (res) => {
        const chunks = [];
        res.on("data", (c) => chunks.push(c));
        res.on("end", () => {
          resolve({
            status: res.statusCode,
            headers: res.headers,
            body: Buffer.concat(chunks).toString("utf8"),
          });
        });
      }
    );
    req.on("timeout", () => req.destroy(new Error(`Timeout: ${urlStr}`)));
    req.on("error", reject);
    req.end();
  });
}

async function verifyEndpoints(state) {
  // 1. HTTP -> HTTPS 301
  const redir = await requestRaw(`${state.httpUrl}/`, "HEAD");
  assert.equal(redir.status, 301, `Expected HTTP 301 redirect, got ${redir.status}`);
  assert.ok(
    String(redir.headers.location || "").startsWith("https://"),
    `Expected HTTPS Location header, got ${redir.headers.location}`
  );

  // 2. HTTPS / (zh-CN) & /en/ (en) -> 200 with exact production CSP, Permissions-Policy, Cache-Control
  const root = await requestRaw(`${state.httpsUrl}/`, "GET");
  assert.equal(root.status, 200, `Expected HTTPS 200 on /, got ${root.status}`);
  assert.equal(root.headers["content-security-policy"], VIMER_HEADERS.CSP, "CSP mismatch on /");
  assert.equal(root.headers["permissions-policy"], VIMER_HEADERS.PERMISSIONS_POLICY, "Permissions-Policy mismatch on /");
  assert.equal(root.headers["x-content-type-options"], "nosniff");
  assert.equal(root.headers["referrer-policy"], "no-referrer");
  assert.equal(root.headers["cache-control"], "no-cache, must-revalidate");

  const enRedir = await requestRaw(`${state.httpsUrl}/en`, "HEAD");
  assert.equal(enRedir.status, 301, `Expected 301 on /en, got ${enRedir.status}`);
  assert.equal(enRedir.headers.location, "/en/");

  const enRoot = await requestRaw(`${state.httpsUrl}/en/`, "GET");
  assert.equal(enRoot.status, 200, `Expected HTTPS 200 on /en/, got ${enRoot.status}`);
  assert.equal(enRoot.headers["content-security-policy"], VIMER_HEADERS.CSP, "CSP mismatch on /en/");
  assert.equal(enRoot.headers["permissions-policy"], VIMER_HEADERS.PERMISSIONS_POLICY, "Permissions-Policy mismatch on /en/");
  assert.equal(enRoot.headers["cache-control"], "no-cache, must-revalidate");

  // 3. Whitelisted ES Modules & vendor file reachable with correct headers
  for (const rel of ["js/main.js", "js/product-copy.js", "js/i18n.js", "js/core/orchestrator.js", "favicon.svg", "vendor/esptool-js/bundle.js"]) {
    const r = await requestRaw(`${state.httpsUrl}/${rel}`, "HEAD");
    assert.equal(r.status, 200, `Expected 200 for /${rel}, got ${r.status}`);
    if (rel.endsWith(".js")) {
      assert.match(String(r.headers["content-type"] || ""), /javascript/i, `Bad MIME for /${rel}`);
      assert.equal(r.headers["cache-control"], "public, max-age=3600, must-revalidate");
    }
  }

  // 4. Non-whitelisted dev/template/research/hidden paths must return 404
  for (const forbidden of [
    "/src/templates/page.html",
    "/scripts/build.mjs",
    "/tests/firmware.test.mjs",
    "/research/package.json",
    "/docs/web-flash-research.md",
    "/diag/index.html",
    "/deploy/DEPLOY.md",
    "/package.json",
    "/.git/config",
    "/../.gitignore",
  ]) {
    const r = await requestRaw(`${state.httpsUrl}${forbidden}`, "HEAD");
    assert.equal(r.status, 404, `Forbidden path ${forbidden} returned ${r.status} instead of 404`);
  }

  return {
    verifiedAt: new Date().toISOString(),
    httpRedirectStatus: redir.status,
    httpsRootStatus: root.status,
    httpsEnStatus: enRoot.status,
    whitelistCount: PRODUCTION_WHITELIST.length,
    cspMatchesProduction: true,
    permissionsPolicyMatchesProduction: true,
    forbiddenPathsBlocked404: true,
  };
}

async function cmdStart(argv) {
  let httpPort = 8080;
  let httpsPort = 8443;
  for (const a of argv) {
    if (a.startsWith("--http-port=")) httpPort = Number(a.slice(12));
    else if (a.startsWith("--https-port=")) httpsPort = Number(a.slice(13));
  }

  const existing = readState();
  if (existing && isPidAlive(existing.pid)) {
    const probe = await verifyEndpoints(existing);
    console.log(`[local:start] Already running (PID ${existing.pid}): ${existing.httpsUrl}/`);
    console.log(JSON.stringify({ alreadyRunning: true, ...existing, verify: probe }, null, 2));
    return;
  }

  fs.mkdirSync(RUNTIME_DIR, { recursive: true });
  fs.rmSync(STATE_FILE, { force: true });
  const outFd = fs.openSync(LOG_FILE, "a");

  const child = spawn(
    process.execPath,
    [
      SERVER_SCRIPT,
      `--http-port=${httpPort}`,
      `--https-port=${httpsPort}`,
      `--state-file=${STATE_FILE}`,
    ],
    {
      detached: true,
      stdio: ["ignore", outFd, outFd],
      windowsHide: true,
    }
  );
  child.unref();
  fs.closeSync(outFd);

  const deadline = Date.now() + 8000;
  let state = null;
  while (Date.now() < deadline) {
    state = readState();
    if (state && isPidAlive(state.pid)) break;
    await new Promise((r) => setTimeout(r, 150));
  }
  if (!state || !isPidAlive(state.pid)) {
    const logTail = fs.existsSync(LOG_FILE) ? fs.readFileSync(LOG_FILE, "utf8").slice(-1000) : "";
    throw new Error(`Local prod-like server failed to start.\n${logTail}`);
  }

  const verify = await verifyEndpoints(state);
  console.log(`[local:start] Ready (PID ${state.pid})`);
  console.log(`  HTTPS (Production-like): ${state.httpsUrl}/`);
  console.log(`  HTTP  (301 Redirect):    ${state.httpUrl}/`);
  console.log(`  TLS Cert (Self-signed):  ${state.certPath}`);
  console.log(`  Security Headers Check:  PASS (CSP + Permissions-Policy + 404 isolation)`);
  console.log(JSON.stringify({ ...state, verify }, null, 2));
}

async function cmdStop() {
  const state = readState();
  if (!state) {
    console.log("[local:stop] Not running (no state file).");
    return;
  }
  if (isPidAlive(state.pid)) {
    try {
      process.kill(state.pid, "SIGTERM");
    } catch {}
    const deadline = Date.now() + 3000;
    while (Date.now() < deadline && isPidAlive(state.pid)) {
      await new Promise((r) => setTimeout(r, 100));
    }
    if (isPidAlive(state.pid)) {
      try {
        process.kill(state.pid, "SIGKILL");
      } catch {}
    }
    console.log(`[local:stop] Stopped PID ${state.pid} (${state.httpsUrl}).`);
  } else {
    console.log(`[local:stop] Cleaned up stale state for PID ${state.pid}.`);
  }
  fs.rmSync(STATE_FILE, { force: true });
}

async function cmdStatus() {
  const state = readState();
  if (!state || !isPidAlive(state.pid)) {
    console.log(JSON.stringify({ running: false }, null, 2));
    process.exit(1);
  }
  const verify = await verifyEndpoints(state);
  console.log(JSON.stringify({ running: true, ...state, verify }, null, 2));
}

async function cmdVerify() {
  const state = readState();
  if (!state || !isPidAlive(state.pid)) {
    console.error("[local:verify] Server is not running. Start it with: npm run local:start");
    process.exit(1);
  }
  const verify = await verifyEndpoints(state);
  console.log("[local:verify] PASS:", JSON.stringify(verify));
}

const cmd = process.argv[2] || "status";
const rest = process.argv.slice(3);

(async () => {
  if (cmd === "start") await cmdStart(rest);
  else if (cmd === "stop") await cmdStop();
  else if (cmd === "status") await cmdStatus();
  else if (cmd === "verify") await cmdVerify();
  else {
    console.error(`Unknown command: ${cmd}. Use start | stop | status | verify.`);
    process.exit(1);
  }
})().catch((err) => {
  console.error(`[local:${cmd}] FAILED:`, err.message);
  process.exit(1);
});
