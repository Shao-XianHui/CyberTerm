/**
 * Phase B-01 Real Browser Read-Only Probe (Chrome & Edge via Playwright).
 *
 * STRICT SAFETY INVARIANT:
 * - Launches local static server over http://localhost:<port> (Secure Context).
 * - Checks Web Serial / WebUSB / Web Crypto availability and reads navigator.serial.getPorts().
 * - NEVER calls requestPort(), port.open(), setSignals(), or sends any data.
 * - Explicitly notes that Playwright cannot bypass browser USB chooser permission prompts.
 */

import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright";
import { startStaticServer } from "./static-server.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const RAW_DIR = path.resolve(__dirname, "../results/raw");

async function probeChannel(channel, baseUrl, runId, screenshotDir) {
  const startedAt = new Date().toISOString();
  let browser = null;
  try {
    browser = await chromium.launch({
      channel,
      headless: true,
    });
  } catch (err) {
    return {
      channel,
      launched: false,
      error: `${err.name || "Error"}: ${err.message || err}`,
      startedAt,
      executionMode: "REAL_BROWSER_READ_ONLY_NO_PORT_OPEN",
      realUsbHardwareVerified: false,
    };
  }

  const browserVersion = browser.version();
  const pagesTested = [];
  try {
    const context = await browser.newContext({
      viewport: { width: 1280, height: 800 },
    });

    for (const target of [
      { id: "main", pathname: "/" },
      { id: "diag", pathname: "/diag/" },
    ]) {
      const page = await context.newPage();
      const requests = [];
      const externalRequests = [];
      const consoleLogs = [];
      const pageErrors = [];

      page.on("request", (req) => {
        const u = req.url();
        requests.push({ url: u, resourceType: req.resourceType() });
        if (!u.startsWith(baseUrl) && !u.startsWith("data:")) {
          externalRequests.push(u);
        }
      });
      page.on("console", (msg) => {
        consoleLogs.push({ type: msg.type(), text: msg.text() });
      });
      page.on("pageerror", (err) => {
        pageErrors.push(String(err));
      });

      const fullUrl = `${baseUrl}${target.pathname}`;
      await page.goto(fullUrl, { waitUntil: "networkidle" });

      const probe = await page.evaluate(async () => {
        const hasSerial = Boolean(navigator.serial);
        const hasUsb = Boolean(navigator.usb);
        const hasCryptoSubtle = Boolean(window.crypto && window.crypto.subtle);
        let authorizedPorts = [];
        let getPortsError = null;
        if (hasSerial && typeof navigator.serial.getPorts === "function") {
          try {
            // Strictly read-only: NEVER call port.open() or requestPort().
            const ports = await navigator.serial.getPorts();
            authorizedPorts = ports.map((p, idx) => {
              const info = typeof p.getInfo === "function" ? p.getInfo() || {} : {};
              return {
                index: idx,
                usbVendorId: info.usbVendorId ?? null,
                usbProductId: info.usbProductId ?? null,
                opened: false,
              };
            });
          } catch (err) {
            getPortsError = String(err && err.message ? err.message : err);
          }
        }
        let authorizedUsbDevices = [];
        if (hasUsb && typeof navigator.usb.getDevices === "function") {
          try {
            const devs = await navigator.usb.getDevices();
            authorizedUsbDevices = devs.map((d) => ({
              vendorId: d.vendorId,
              productId: d.productId,
              productName: d.productName || null,
              serialNumber: d.serialNumber || null,
            }));
          } catch (_) {}
        }
        const unsupportedBanner = document.getElementById("unsupported-banner");
        const btnConnect = document.getElementById("btn-connect");
        const btnStart = document.getElementById("btn-start");
        const envStatus = document.getElementById("env-status");
        return {
          title: document.title,
          locationHref: window.location.href,
          userAgent: navigator.userAgent,
          isSecureContext: Boolean(window.isSecureContext),
          hasWebSerial: hasSerial,
          hasSerialRequestPort: Boolean(hasSerial && typeof navigator.serial.requestPort === "function"),
          hasSerialGetPorts: Boolean(hasSerial && typeof navigator.serial.getPorts === "function"),
          hasWebUsb: hasUsb,
          hasWebCryptoSubtle: hasCryptoSubtle,
          authorizedSerialPortsCount: authorizedPorts.length,
          authorizedSerialPorts: authorizedPorts,
          getPortsError,
          authorizedUsbDevicesCount: authorizedUsbDevices.length,
          authorizedUsbDevices,
          uiChecks: {
            unsupportedBannerHidden: unsupportedBanner ? unsupportedBanner.hidden : null,
            btnConnectDisabled: btnConnect ? btnConnect.disabled : null,
            btnStartDisabled: btnStart ? btnStart.disabled : null,
            diagEnvStatusText: envStatus ? envStatus.textContent : null,
          },
        };
      });

      let screenshotPath = null;
      if (screenshotDir) {
        fs.mkdirSync(screenshotDir, { recursive: true });
        screenshotPath = path.join(screenshotDir, `${runId}-${channel}-${target.id}.png`);
        await page.screenshot({ path: screenshotPath, fullPage: true });
      }

      pagesTested.push({
        pageId: target.id,
        url: fullUrl,
        probe,
        requestCount: requests.length,
        loadedEsptoolBundle: requests.some((r) => r.url.includes("esptool-js")),
        externalRequests,
        consoleErrors: consoleLogs.filter((c) => c.type === "error"),
        consoleLogs,
        pageErrors,
        screenshotRelPath: screenshotPath ? path.relative(path.resolve(__dirname, ".."), screenshotPath).replace(/\\/g, "/") : null,
      });

      await page.close();
    }
    await context.close();
  } finally {
    await browser.close();
  }

  return {
    channel,
    launched: true,
    browserVersion,
    startedAt,
    completedAt: new Date().toISOString(),
    executionMode: "REAL_BROWSER_READ_ONLY_NO_PORT_OPEN",
    serialPortOpened: false,
    dataSentToDevice: false,
    realUsbHardwareVerified: false,
    permissionBoundaryNote:
      "Fresh Playwright browser profiles have 0 pre-authorized Web Serial ports; Playwright cannot bypass browser Web Serial chooser permission prompts.",
    pagesTested,
  };
}

export async function runRealBrowserProbes(runId = `probe-${Date.now()}`, screenshotDir = RAW_DIR) {
  const srv = await startStaticServer();
  try {
    const chrome = await probeChannel("chrome", srv.baseUrl, runId, screenshotDir);
    const edge = await probeChannel("msedge", srv.baseUrl, runId, screenshotDir);
    return {
      runId,
      baseUrl: srv.baseUrl,
      executionMode: "REAL_BROWSER_READ_ONLY_NO_PORT_OPEN",
      serialPortOpened: false,
      dataSentToDevice: false,
      realUsbHardwareVerified: false,
      browsers: [chrome, edge],
    };
  } finally {
    await srv.close();
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const runId = `B01-probe-${new Date().toISOString().replace(/[:.]/g, "-").slice(0, 19)}`;
  const res = await runRealBrowserProbes(runId, RAW_DIR);
  console.log(JSON.stringify(res, null, 2));
}
