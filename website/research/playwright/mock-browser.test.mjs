/**
 * SIMULATED (MOCK) Playwright browser tests for local test harness verification.
 *
 * IMPORTANT BOUNDARY:
 * These tests inject a fake navigator.serial object from fixtures/mock-webserial-fixture.json.
 * Passing these tests proves ONLY local UI / harness behavior — NEVER real USB hardware success.
 */

import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright";
import { startStaticServer } from "./static-server.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const fixture = JSON.parse(
  fs.readFileSync(path.resolve(__dirname, "../fixtures/mock-webserial-fixture.json"), "utf8")
);

test("[SIMULATED_MOCK_ONLY] official page & diag page read mocked getPorts() without calling open()", async () => {
  const srv = await startStaticServer();
  const browser = await chromium.launch({ channel: "chrome", headless: true });
  try {
    const context = await browser.newContext({ viewport: { width: 1280, height: 800 } });
    await context.addInitScript((mockData) => {
      window.__MOCK_OPEN_CALLS = 0;
      const listeners = new Map();
      const mockPorts = mockData.ports.map((p) => ({
        getInfo: () => ({ usbVendorId: p.usbVendorId, usbProductId: p.usbProductId }),
        open: async () => {
          window.__MOCK_OPEN_CALLS += 1;
          throw new Error("B-01 forbidden: open() must never be called");
        },
        addEventListener: () => {},
        removeEventListener: () => {},
      }));
      const mockSerial = {
        getPorts: async () => mockPorts,
        requestPort: async () => mockPorts[0],
        addEventListener: (ev, fn) => listeners.set(ev, fn),
        removeEventListener: (ev) => listeners.delete(ev),
      };
      Object.defineProperty(navigator, "serial", {
        configurable: true,
        value: mockSerial,
      });
    }, fixture);

    // 1. Official page read-only capability check
    const pageMain = await context.newPage();
    await pageMain.goto(`${srv.baseUrl}/`, { waitUntil: "networkidle" });
    const mainState = await pageMain.evaluate(() => ({
      unsupportedHidden: document.getElementById("unsupported-banner").hidden,
      connectDisabled: document.getElementById("btn-connect").disabled,
      startDisabled: document.getElementById("btn-start").disabled,
      openCalls: window.__MOCK_OPEN_CALLS,
    }));
    assert.equal(mainState.unsupportedHidden, true);
    assert.equal(mainState.connectDisabled, false);
    assert.equal(mainState.startDisabled, true);
    assert.equal(mainState.openCalls, 0);
    await pageMain.close();

    // 2. Diagnostic page read-only getPorts() check
    const pageDiag = await context.newPage();
    await pageDiag.goto(`${srv.baseUrl}/diag/`, { waitUntil: "networkidle" });
    await pageDiag.waitForFunction(() =>
      (document.getElementById("val-ports").textContent || "").startsWith("2 ")
    );
    const diagState = await pageDiag.evaluate(() => ({
      portsText: document.getElementById("val-ports").textContent,
      authChecked: document.getElementById("chk-auth-reset").checked,
      touchDisabled: document.getElementById("btn-touch-1200").disabled,
      openCalls: window.__MOCK_OPEN_CALLS,
    }));
    assert.match(diagState.portsText, /^2 \[P1\(303a:1001\), P2\(303a:1001\)\]$/);
    assert.equal(diagState.authChecked, false);
    assert.equal(diagState.touchDisabled, true);
    assert.equal(diagState.openCalls, 0);
    await pageDiag.close();

    await context.close();
  } finally {
    await browser.close();
    await srv.close();
  }
});
