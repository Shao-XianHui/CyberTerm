/**
 * Phase E3 / Local Production-like Automated Browser Test Suite (Real Chrome & Edge via Playwright).
 *
 * Strictly separates:
 * - SUITE_A_LOCAL_PROD_HTTPS: Real unmodified production runtime files served over local HTTPS
 *   by website/local-prod/server.mjs with exact vimer.top Nginx CSP, Permissions-Policy,
 *   HTTP->HTTPS 301 redirect, and 16-file whitelist 404 isolation (ZERO mocks, ZERO serial ports opened).
 * - SUITE_B_SIMULATED_UI_E2E: Simulated mock Web Serial & mocked esptool-js bundle testing
 *   all UI flows end-to-end against unmodified production main.js & js/core/*.js over local HTTPS.
 *   (Explicitly tagged SIMULATED_MOCK_ONLY — never substitutes for Phase E4 real hardware!)
 */

import http from "node:http";
import https from "node:https";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import assert from "node:assert/strict";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright";
import { createLocalProdServers, RUNTIME_DIR, VIMER_HEADERS } from "../../local-prod/server.mjs";
import { PRODUCT_COPY } from "../../js/product-copy.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RESEARCH_ROOT = path.resolve(__dirname, "..");
const WEBSITE_ROOT = path.resolve(RESEARCH_ROOT, "..");
const REPO_ROOT = path.resolve(WEBSITE_ROOT, "..");
const V195_PATH = path.join(REPO_ROOT, "build", "CyberTerm-V1.9.5.bin");
const LOCAL_REPORTS_DIR = path.join(RUNTIME_DIR, "reports");
const RESEARCH_RESULTS_DIR = path.join(RESEARCH_ROOT, "results", "e3");

function headRaw(urlStr) {
  return new Promise((resolve, reject) => {
    const u = new URL(urlStr);
    const mod = u.protocol === "https:" ? https : http;
    const req = mod.request(u, { method: "HEAD", rejectUnauthorized: false, timeout: 4000 }, (res) => {
      res.resume();
      res.on("end", () => resolve({ status: res.statusCode, headers: res.headers }));
    });
    req.on("error", reject);
    req.end();
  });
}

function buildCanonicalPartitionBytes() {
  const entries = [
    { type: 0x01, subtype: 0x02, offset: 0x9000, size: 0x5000, label: "nvs" },
    { type: 0x01, subtype: 0x00, offset: 0xe000, size: 0x2000, label: "otadata" },
    { type: 0x00, subtype: 0x10, offset: 0x10000, size: 0x300000, label: "app0" },
    { type: 0x00, subtype: 0x11, offset: 0x310000, size: 0x300000, label: "app1" },
    { type: 0x01, subtype: 0x81, offset: 0x610000, size: 0x9e0000, label: "ffat" },
    { type: 0x01, subtype: 0x03, offset: 0xff0000, size: 0x10000, label: "coredump" },
  ];
  const buf = new Uint8Array(0xc00);
  buf.fill(0xff);
  const view = new DataView(buf.buffer);
  let off = 0;
  for (const e of entries) {
    buf[off] = 0xaa;
    buf[off + 1] = 0x50;
    buf[off + 2] = e.type;
    buf[off + 3] = e.subtype;
    view.setUint32(off + 4, e.offset, true);
    view.setUint32(off + 8, e.size, true);
    buf.fill(0x00, off + 12, off + 32);
    for (let i = 0; i < e.label.length && i < 16; i++) buf[off + 12 + i] = e.label.charCodeAt(i);
    off += 32;
  }
  const md5 = crypto.createHash("md5").update(buf.subarray(0, off)).digest();
  buf[off] = 0xeb;
  buf[off + 1] = 0xeb;
  buf.fill(0xff, off + 2, off + 16);
  buf.set(md5, off + 16);
  return Array.from(buf);
}

const CANONICAL_PART_ARR = buildCanonicalPartitionBytes();
const V195_BYTES = new Uint8Array(fs.readFileSync(V195_PATH));
const V195_PADDED = (() => {
  const rem = V195_BYTES.length % 4;
  if (rem === 0) return V195_BYTES;
  const out = new Uint8Array(V195_BYTES.length + (4 - rem));
  out.set(V195_BYTES, 0);
  out.fill(0xff, V195_BYTES.length);
  return out;
})();
const V195_MD5 = crypto.createHash("md5").update(V195_PADDED).digest("hex");

function buildMockVendorBundleSource(scenario) {
  return `
const PART_BYTES = new Uint8Array(${JSON.stringify(CANONICAL_PART_ARR)});
const EXPECTED_MD5 = ${JSON.stringify(V195_MD5)};
const SCENARIO = ${JSON.stringify(scenario)};

export class Transport {
  constructor(port) { this.port = port; }
  async disconnect() {}
}

export class ESPLoader {
  constructor(opts) {
    this.transport = opts.transport;
    this.IS_STUB = false;
    this.secureDownloadMode = false;
    this.syncStubDetected = false;
    this.lastWritten = null;
    this.regs = new Map([
      [0x3fcef14c, 4],
      [0x6000812c, 1],
      [0x60004038, 0x23],
      [0x60008098, 0x3807fe00],
      [0x6000809c, 0x000109a0],
      [0x600080b4, 0x84b00000],
    ]);
  }
  async openAndSync(mode) {
    if (mode !== "no_reset") throw new Error("Expected no_reset");
    if (this.transport.port.__mode !== "rom") throw new Error("Failed to connect with the device");
  }
  async identifyChip() {
    return { CHIP_NAME: "ESP32-S3", readMac: async () => "44:b1:76:a3:2c:08" };
  }
  applyDetectedChip(c) { this.chip = c; }
  async getChipId() { return 9; }
  async getSecurityInfo() { return { flags: 0, flashCryptCnt: 0, chipId: 9, parsedFlags: { SECURE_DOWNLOAD_ENABLE: false } }; }
  async readReg(addr) { return this.regs.get(addr) ?? 0; }
  async writeReg(addr, val, mask = 0xffffffff) {
    const old = this.regs.get(addr) ?? 0;
    const next = ((old & ~mask) | (val & mask)) >>> 0;
    this.regs.set(addr, next);
    if (addr === 0x6000812c && (next & 1) === 0) this.regs.set(0x60004038, 0x2b);
    if (addr === 0x60008098 && next === 0xc0012114 && window.__mockOnRwdt) {
      window.__mockOnRwdt(this.transport.port);
    }
  }
  async runStub() { this.IS_STUB = true; }
  async detectFlashSize() { return "16MB"; }
  async readFlash(offset, size) {
    if (offset === 0x8000) return PART_BYTES;
    if (offset === 0x10000 && this.lastWritten) return this.lastWritten.subarray(0, size);
    return new Uint8Array(size);
  }
  async writeFlash(opts) {
    const data = opts.fileArray[0].data;
    opts.reportProgress(0, Math.floor(data.length / 2), data.length);
    if (SCENARIO === "mid_disconnect") {
      window.__mockEmit("disconnect", this.transport.port);
      throw new Error("USB device lost");
    }
    this.lastWritten = data;
    opts.reportProgress(0, data.length, data.length);
  }
  async flashMd5sum() { return EXPECTED_MD5; }
}
`;
}

function buildMockSerialInitScript(scenario) {
  return `
(() => {
  const scenario = ${JSON.stringify(scenario)};
  const listeners = { connect: new Set(), disconnect: new Set() };
  function emit(type, port) {
    for (const fn of listeners[type] || []) fn({ target: port });
  }
  window.__mockEmit = emit;

  function makePort(mode, { dsrReply = "\\x1b[5;1R", onOpen, onSetSignals } = {}) {
    return {
      __mode: mode,
      getInfo: () => ({ usbVendorId: 0x303a, usbProductId: 0x1001 }),
      open: async (opts) => { if (onOpen) await onOpen(opts); },
      close: async () => {},
      setSignals: async (sig) => { if (onSetSignals) await onSetSignals(sig); },
      writable: { getWriter: () => ({ write: async () => {}, releaseLock: () => {} }) },
      readable: {
        getReader: () => {
          let sent = false;
          return {
            read: async () => {
              if (!sent && dsrReply !== null) {
                sent = true;
                return { done: false, value: new TextEncoder().encode(dsrReply) };
              }
              return { done: true, value: undefined };
            },
            cancel: async () => {},
            releaseLock: () => {},
          };
        },
      },
    };
  }

  let queue = [];
  if (scenario === "first_visit_success") {
    const pAppAfter = makePort("app", { dsrReply: "\\x1b[5;1R" });
    const pRom = makePort("rom", {
      onSetSignals: async (sig) => {
        if (sig.requestToSend === false) {
          setTimeout(() => emit("disconnect", pRom), 30);
          setTimeout(() => emit("connect", pAppAfter), 90);
        }
      },
    });
    const pApp1 = makePort("app", {
      onOpen: async (opts) => {
        if (opts.baudRate === 1200) {
          setTimeout(() => emit("disconnect", pApp1), 25);
          throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
        }
      },
    });
    queue = [pApp1, pRom];
  } else if (scenario === "repeat_visit_rwdt_silent") {
    const pAppSilent = makePort("app", { dsrReply: null });
    const pTransient = makePort("rom");
    const pRomAuto = makePort("rom", { onSetSignals: async () => {} });
    window.__mockOnRwdt = (romPort) => {
      setTimeout(() => emit("disconnect", romPort), 30);
      setTimeout(() => emit("connect", pTransient), 70);
      setTimeout(() => emit("disconnect", pTransient), 120);
      setTimeout(() => emit("connect", pAppSilent), 160);
    };
    const pApp1 = makePort("app", {
      onOpen: async (opts) => {
        if (opts.baudRate === 1200) {
          setTimeout(() => emit("disconnect", pApp1), 25);
          setTimeout(() => emit("connect", pRomAuto), 80);
          throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
        }
      },
    });
    queue = [pApp1];
  } else if (scenario === "cancel_picker") {
    queue = [];
  } else if (scenario === "mid_disconnect") {
    queue = [makePort("rom")];
  }

  const fakeSerial = {
    addEventListener: (t, fn) => listeners[t]?.add(fn),
    removeEventListener: (t, fn) => listeners[t]?.delete(fn),
    getPorts: async () => [],
    requestPort: async () => {
      if (!queue.length) throw Object.assign(new Error("No port selected"), { name: "NotFoundError" });
      return queue.shift();
    },
  };
  Object.defineProperty(navigator, "serial", { value: fakeSerial, configurable: true });
})();
`;
}

async function runBrowserSuite(browserSpec, serverInfo) {
  const baseUrl = serverInfo.httpsUrl;
  const browser = await chromium.launch({
    executablePath: browserSpec.executablePath,
    headless: true,
  });
  const report = {
    browser: browserSpec.name,
    version: browser.version(),
    suiteA_LocalProdHttpsLoad: null,
    suiteB_SimulatedE2E: [],
  };

  try {
    // SUITE A: Real Local Production-like HTTPS Page Load under exact vimer.top headers (ZERO Mock)
    {
      const context = await browser.newContext({ ignoreHTTPSErrors: true });
      const page = await context.newPage();
      const consoleErrors = [];
      const pageErrors = [];
      const failedResponses = [];
      const externalRequests = [];
      const loadedUrls = [];
      let rootHeaders = {};

      page.on("console", (msg) => {
        if (msg.type() === "error") consoleErrors.push(msg.text());
      });
      page.on("pageerror", (err) => pageErrors.push(err.message));
      page.on("response", (res) => {
        loadedUrls.push(res.url());
        if (res.url() === baseUrl + "/") rootHeaders = res.headers();
        if (res.status() >= 400) failedResponses.push(`${res.status()} ${res.url()}`);
      });
      page.on("request", (req) => {
        if (!req.url().startsWith(baseUrl)) externalRequests.push(req.url());
      });

      await page.goto(baseUrl + "/", { waitUntil: "networkidle" });
      const envProbe = await page.evaluate(() => ({
        protocol: window.location.protocol,
        isSecureContext: window.isSecureContext,
        hasSerial: "serial" in navigator,
        hasUsb: "usb" in navigator,
        hasCryptoSubtle: Boolean(window.crypto && window.crypto.subtle),
        title: document.title,
        metaState: document.getElementById("meta-state")?.textContent,
        faqCount: document.querySelectorAll(".faq-section details").length,
        hasNoscript: Boolean(document.querySelector("noscript")),
      }));

      await page.locator(".faq-section details summary").first().click();
      const firstFaqOpen = await page.locator(".faq-section details").first().evaluate((el) => el.open);

      // Verify built bilingual pages (/ zh-CN <-> /en/ en) match canonical PRODUCT_COPY without errors
      assert.equal(await page.textContent("#hero-lead"), PRODUCT_COPY["zh-CN"].tagline);
      assert.equal(await page.textContent("#hero-manifesto"), PRODUCT_COPY["zh-CN"].manifesto);

      // Idle click navigates natively to built /en/ static page
      await Promise.all([page.waitForURL(baseUrl + "/en/"), page.click("#lang-en")]);
      assert.equal(await page.evaluate(() => document.documentElement.lang), "en");
      assert.equal(await page.textContent("#hero-lead"), PRODUCT_COPY.en.tagline);
      assert.equal(await page.textContent("#hero-desc"), PRODUCT_COPY.en.summary);
      assert.equal(await page.textContent("#hero-cap-0"), PRODUCT_COPY.en.capabilities[0]);
      assert.equal(await page.textContent("#hero-manifesto"), PRODUCT_COPY.en.manifesto);
      assert.equal(await page.textContent("#flash-title"), "Local Firmware Flasher");
      assert.equal(await page.textContent("#meta-state"), "Idle");

      // In-place language switch while a firmware file is loaded must preserve selected file & state without page reload
      await page.setInputFiles("#file-input", V195_PATH);
      await page.waitForFunction(() => (document.getElementById("file-status")?.textContent || "").includes("CyberTerm-V1.9.5.bin"));
      await page.click("#lang-zh");
      assert.equal(page.url(), baseUrl + "/en/", "Active state language switch must stay in-place without dropping session");
      assert.equal(await page.evaluate(() => document.documentElement.lang), "zh-CN");
      assert.equal(await page.textContent("#hero-lead"), PRODUCT_COPY["zh-CN"].tagline);
      assert.match(await page.textContent("#file-status"), /CyberTerm-V1\.9\.5\.bin/);

      // Return to / cleanly
      await page.goto(baseUrl + "/", { waitUntil: "networkidle" });
      assert.equal(await page.evaluate(() => document.documentElement.lang), "zh-CN");

      const loadedEsptoolOnInit = loadedUrls.some((u) => u.includes("esptool-js"));
      const loadedFavicon = loadedUrls.some((u) => u.endsWith("/favicon.svg"));
      const loadedCoreModules = loadedUrls.filter((u) => u.includes("/js/core/")).length;

      assert.equal(consoleErrors.length, 0, `Console errors: ${consoleErrors.join("; ")}`);
      assert.equal(pageErrors.length, 0, `Page errors: ${pageErrors.join("; ")}`);
      assert.equal(failedResponses.length, 0, `Failed responses: ${failedResponses.join("; ")}`);
      assert.equal(externalRequests.length, 0, `External requests: ${externalRequests.join("; ")}`);
      assert.equal(loadedEsptoolOnInit, false, "esptool-js must NOT load on initial page load");
      assert.equal(loadedFavicon, true, "favicon.svg should load cleanly");
      assert.ok(loadedCoreModules >= 7, `Expected >=7 core modules loaded, got ${loadedCoreModules}`);
      assert.equal(rootHeaders["content-security-policy"], VIMER_HEADERS.CSP);
      assert.equal(rootHeaders["permissions-policy"], VIMER_HEADERS.PERMISSIONS_POLICY);
      assert.equal(envProbe.protocol, "https:");
      assert.equal(envProbe.isSecureContext, true);
      assert.equal(envProbe.hasSerial, true);
      assert.equal(envProbe.hasUsb, true);
      assert.equal(envProbe.metaState, "Idle");
      assert.equal(firstFaqOpen, true);

      report.suiteA_LocalProdHttpsLoad = {
        mode: "LOCAL_PRODUCTION_LIKE_HTTPS_ZERO_MOCK",
        passed: true,
        httpsOrigin: baseUrl,
        consoleErrors: consoleErrors.length,
        pageErrors: pageErrors.length,
        failedResponses: failedResponses.length,
        externalRequests: externalRequests.length,
        loadedEsptoolOnInit,
        loadedFavicon,
        loadedCoreModules,
        envProbe,
      };
      await context.close();
    }

    // SUITE B: Simulated UI E2E Flows over Local Production-like HTTPS (clearly labeled SIMULATED_MOCK_ONLY)
    const runMockFlow = async (flowName, scenario, fn) => {
      const context = await browser.newContext({ ignoreHTTPSErrors: true });
      await context.addInitScript(buildMockSerialInitScript(scenario));
      const page = await context.newPage();
      const pageErrors = [];
      page.on("pageerror", (e) => pageErrors.push(e.message));
      await page.route("**/vendor/esptool-js/bundle.js", (route) =>
        route.fulfill({
          status: 200,
          contentType: "text/javascript; charset=utf-8",
          body: buildMockVendorBundleSource(scenario),
        })
      );
      await page.goto(baseUrl + "/", { waitUntil: "networkidle" });
      await fn(page);
      assert.equal(pageErrors.length, 0, `${flowName} page errors: ${pageErrors.join("; ")}`);
      report.suiteB_SimulatedE2E.push({ flowName, mode: "SIMULATED_MOCK_ONLY", passed: true });
      await context.close();
    };

    await runMockFlow("first_visit_full_flash_success", "first_visit_success", async (page) => {
      await page.click("#btn-connect");
      await page.waitForSelector("#reauth-panel:not([hidden])", { timeout: 6000 });
      assert.equal(await page.textContent("#meta-state"), "AwaitingRomReauth");

      await page.click("#btn-authorize-rom");
      await page.waitForFunction(() => document.getElementById("meta-state")?.textContent === "ReadyToFlash", null, { timeout: 6000 });
      assert.match(await page.textContent("#device-status"), /44:b1:76:a3:2c:08/);

      await page.setInputFiles("#file-input", V195_PATH);
      await page.waitForFunction(() => !document.getElementById("btn-start")?.disabled, null, { timeout: 5000 });
      await page.click("#btn-start");
      await page.waitForSelector("#confirm-panel:not([hidden])");
      assert.equal(await page.textContent("#confirm-mac"), "44:b1:76:a3:2c:08");

      await page.check("#confirm-board-ack");
      await page.click("#btn-confirm-write");
      await page.waitForFunction(() => document.getElementById("meta-state")?.textContent === "Success", null, { timeout: 10000 });
      assert.equal(await page.textContent("#progress-meta"), "100%");
    });

    await runMockFlow("repeat_visit_rwdt_written_unconfirmed", "repeat_visit_rwdt_silent", async (page) => {
      await page.setInputFiles("#file-input", V195_PATH);
      await page.click("#btn-connect");
      await page.waitForFunction(() => document.getElementById("meta-state")?.textContent === "ReadyToFlash", null, { timeout: 6000 });
      assert.equal(await page.isHidden("#reauth-panel"), true);

      await page.click("#btn-start");
      await page.check("#confirm-board-ack");
      await page.click("#btn-confirm-write");
      await page.waitForFunction(
        () => document.getElementById("meta-state")?.textContent === "WrittenUnconfirmed",
        null,
        { timeout: 10000 }
      );
    });

    await runMockFlow("cancel_picker_recovery", "cancel_picker", async (page) => {
      await page.click("#btn-connect");
      await page.waitForSelector("#feedback-box:not([hidden])");
      assert.equal(await page.textContent("#meta-state"), "Idle");
      assert.equal(await page.isDisabled("#btn-connect"), false);
    });

    await runMockFlow("tricolor_blocks_mono_firmware", "cancel_picker", async (page) => {
      await page.click("#board-tricolor");
      await page.setInputFiles("#file-input", V195_PATH);
      await page.waitForSelector("#error-box:not([hidden])");
      assert.match(await page.textContent("#error-title"), /黑白屏专用固件/);
      assert.equal(await page.isDisabled("#btn-start"), true);
    });

    await runMockFlow("mid_flash_disconnect_error_recovery", "mid_disconnect", async (page) => {
      await page.setInputFiles("#file-input", V195_PATH);
      await page.click("#btn-connect");
      await page.waitForFunction(() => document.getElementById("meta-state")?.textContent === "ReadyToFlash", null, { timeout: 5000 });
      await page.click("#btn-start");
      await page.check("#confirm-board-ack");
      await page.click("#btn-confirm-write");
      await page.waitForFunction(() => document.getElementById("meta-state")?.textContent === "Error", null, { timeout: 6000 });
      assert.equal(await page.isHidden("#recovery-hint"), false);
      assert.equal(await page.isDisabled("#btn-connect"), false);
    });
  } finally {
    await browser.close();
  }
  return report;
}

async function main() {
  const archiveResearch = process.argv.includes("--archive-research");
  const srv = createLocalProdServers({ httpPort: 0, httpsPort: 0 });
  const serverInfo = await srv.start();

  const browsers = [
    { name: "Chrome", executablePath: "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe" },
    { name: "Edge", executablePath: "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe" },
  ];

  const allReports = [];
  let httpRedirectCheck = null;
  let forbidden404Check = null;
  try {
    // Verify HTTP->HTTPS 301 & 404 isolation before browser tests
    const redir = await headRaw(`${serverInfo.httpUrl}/`);
    assert.equal(redir.status, 301);
    assert.equal(redir.headers.location, `${serverInfo.httpsUrl}/`);
    httpRedirectCheck = { status: redir.status, location: redir.headers.location };

    const blockedPaths = ["/src/templates/page.html", "/scripts/build.mjs", "/research/package.json", "/tests/firmware.test.mjs", "/docs/web-flash-research.md", "/.git/config"];
    for (const p of blockedPaths) {
      const r = await headRaw(`${serverInfo.httpsUrl}${p}`);
      assert.equal(r.status, 404, `Forbidden path ${p} must return 404`);
    }
    forbidden404Check = { paths: blockedPaths, allReturned404: true };

    for (const b of browsers) {
      if (!fs.existsSync(b.executablePath)) {
        throw new Error(`Browser not found: ${b.executablePath}`);
      }
      const r = await runBrowserSuite(b, serverInfo);
      allReports.push(r);
      console.log(
        `[PASS] ${r.browser} ${r.version}: Suite A (Local Prod HTTPS + CSP + WebSerial/WebUSB) PASS | Suite B (Simulated UI E2E) ${r.suiteB_SimulatedE2E.length}/${r.suiteB_SimulatedE2E.length} PASS`
      );
    }
  } finally {
    await srv.stop();
  }

  const outDir = archiveResearch ? RESEARCH_RESULTS_DIR : LOCAL_REPORTS_DIR;
  fs.mkdirSync(outDir, { recursive: true });
  const ts = new Date().toISOString().replace(/[:.]/g, "-");
  const outPath = path.join(outDir, `E3-local-prod-playwright-${ts}.json`);
  fs.writeFileSync(
    outPath,
    JSON.stringify(
      {
        phase: "E3-LocalProd",
        timestamp: new Date().toISOString(),
        environmentType: "LOCAL_PRODUCTION_LIKE_HTTPS + SIMULATED_MOCK_E2E",
        realHardwareTested: false,
        productionServerTouched: false,
        httpRedirectCheck,
        forbidden404Check,
        vimerCspEnforced: VIMER_HEADERS.CSP,
        vimerPermissionsPolicyEnforced: VIMER_HEADERS.PERMISSIONS_POLICY,
        browsers: allReports,
      },
      null,
      2
    ) + "\n",
    "utf8"
  );
  console.log(`Archived Playwright E2E report: ${outPath}`);
}

main().catch((err) => {
  console.error("E3 Playwright suite FAILED:", err);
  process.exit(1);
});
