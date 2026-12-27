import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { fileURLToPath } from "node:url";

import {
  APP_OFFSET,
  ESP32S3_CHIP_ID,
  PARTITION_SIZE,
  validateFirmwareImage,
} from "../js/firmware.js";
import {
  FlashController,
  State,
  classifyError,
  detectEnvironment,
} from "../js/flasher.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const v195Path = path.resolve(__dirname, "..", "..", "build", "CyberTerm-V1.9.5.bin");

function buildCanonicalPartitionTable() {
  const entries = [
    { type: 0x01, subtype: 0x02, offset: 0x9000, size: 0x5000, label: "nvs" },
    { type: 0x01, subtype: 0x00, offset: 0xE000, size: 0x2000, label: "otadata" },
    { type: 0x00, subtype: 0x10, offset: 0x10000, size: 0x300000, label: "app0" },
    { type: 0x00, subtype: 0x11, offset: 0x310000, size: 0x300000, label: "app1" },
    { type: 0x01, subtype: 0x81, offset: 0x610000, size: 0x9E0000, label: "ffat" },
    { type: 0x01, subtype: 0x03, offset: 0xFF0000, size: 0x10000, label: "coredump" },
  ];
  const buf = new Uint8Array(PARTITION_SIZE);
  buf.fill(0xFF);
  const view = new DataView(buf.buffer);
  let off = 0;
  for (const e of entries) {
    buf[off] = 0xAA;
    buf[off + 1] = 0x50;
    buf[off + 2] = e.type;
    buf[off + 3] = e.subtype;
    view.setUint32(off + 4, e.offset, true);
    view.setUint32(off + 8, e.size, true);
    buf.fill(0x00, off + 12, off + 32);
    for (let i = 0; i < e.label.length && i < 16; i++) {
      buf[off + 12 + i] = e.label.charCodeAt(i);
    }
    off += 32;
  }
  const md5 = crypto.createHash("md5").update(buf.subarray(0, off)).digest();
  buf[off] = 0xEB;
  buf[off + 1] = 0xEB;
  buf.fill(0xFF, off + 2, off + 16);
  buf.set(md5, off + 16);
  return buf;
}

function makeMockPort({ vid = 0x303A, pid = 0x1001, dsrReply = "\x1b[5;1R" } = {}) {
  const listeners = new Map();
  let opened = false;
  let closeCount = 0;
  return {
    get closedCount() {
      return closeCount;
    },
    getInfo() {
      return { usbVendorId: vid, usbProductId: pid };
    },
    addEventListener(type, fn) {
      listeners.set(type, fn);
    },
    removeEventListener(type, fn) {
      if (listeners.get(type) === fn) listeners.delete(type);
    },
    emitDisconnect() {
      const fn = listeners.get("disconnect");
      if (fn) fn();
    },
    async open() {
      opened = true;
    },
    async close() {
      if (opened) {
        opened = false;
        closeCount += 1;
      }
    },
    writable: {
      getWriter() {
        return {
          async write() {},
          releaseLock() {},
        };
      },
    },
    readable: {
      getReader() {
        let sent = false;
        return {
          async read() {
            if (!sent && dsrReply !== null) {
              sent = true;
              return { done: false, value: new TextEncoder().encode(dsrReply) };
            }
            return { done: true, value: undefined };
          },
          async cancel() {},
          releaseLock() {},
        };
      },
    },
  };
}

function createVendorMock(overrides = {}) {
  const calls = {
    disconnects: 0,
    mainModes: [],
    writeOpts: null,
    md5Args: null,
    afterModes: [],
  };

  class MockTransport {
    constructor(port) {
      this.port = port;
    }
    async disconnect() {
      calls.disconnects += 1;
    }
  }

  class MockESPLoader {
    constructor(opts) {
      this.transport = opts.transport;
      this.terminal = opts.terminal;
      this.secureDownloadMode = Boolean(overrides.secureDownloadMode);
    }
    async main(mode) {
      calls.mainModes.push(mode);
      if (overrides.main) return overrides.main(mode);
      return overrides.chipName || "ESP32-S3";
    }
    async getSecurityInfo() {
      if (overrides.getSecurityInfo) return overrides.getSecurityInfo();
      return {
        chipId: overrides.chipId !== undefined ? overrides.chipId : ESP32S3_CHIP_ID,
        flashCryptCnt: overrides.flashCryptCnt || 0,
      };
    }
    async detectFlashSize() {
      return overrides.flashSize !== undefined ? overrides.flashSize : "16MB";
    }
    async readFlash(offset, size) {
      if (overrides.readFlash) return overrides.readFlash(offset, size);
      return buildCanonicalPartitionTable();
    }
    async writeFlash(opts) {
      calls.writeOpts = opts;
      if (overrides.writeFlash) return overrides.writeFlash(opts);
      if (opts.reportProgress) {
        opts.reportProgress(0, 250, 1000);
        opts.reportProgress(0, 600, 1000);
        // Simulate out-of-order lower value to test monotonicity guard
        opts.reportProgress(0, 400, 1000);
        opts.reportProgress(0, 1000, 1000);
      }
    }
    async flashMd5sum(addr, size) {
      calls.md5Args = { addr, size };
      if (overrides.flashMd5sum) return overrides.flashMd5sum(addr, size);
      return overrides.md5Result;
    }
    async after(mode) {
      calls.afterModes.push(mode);
    }
  }

  return {
    calls,
    loader: async () => ({ Transport: MockTransport, ESPLoader: MockESPLoader }),
  };
}

let cachedV195 = null;
async function getV195() {
  if (!cachedV195) {
    const bytes = new Uint8Array(fs.readFileSync(v195Path));
    const validation = await validateFirmwareImage(bytes, "CyberTerm-V1.9.5.bin");
    assert.equal(validation.ok, true);
    cachedV195 = { bytes, validation };
  }
  return cachedV195;
}

test("detectEnvironment reports insecure context, missing Web Serial, missing Web Crypto, and supported HTTPS", () => {
  assert.equal(detectEnvironment({ isSecureContext: false }).code, "INSECURE_CONTEXT");
  assert.equal(detectEnvironment({ isSecureContext: true, navigator: {} }).code, "NO_WEB_SERIAL");
  assert.equal(
    detectEnvironment({
      isSecureContext: true,
      navigator: { serial: { requestPort() {} } },
      crypto: {},
    }).code,
    "NO_WEB_CRYPTO"
  );
  assert.equal(
    detectEnvironment({
      isSecureContext: true,
      navigator: { serial: { requestPort() {} } },
      crypto: { subtle: {} },
    }).supported,
    true
  );
});

test("connectDevice cancellation is treated as non-severe notice, and port busy maps to PORT_BUSY", async () => {
  const cancelCtrl = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: {
      async requestPort() {
        const err = new Error("No port selected by the user.");
        err.name = "NotFoundError";
        throw err;
      },
    },
  });
  await cancelCtrl.connectDevice();
  assert.equal(cancelCtrl.state, State.Idle);
  assert.equal(cancelCtrl.error, null);
  assert.ok(cancelCtrl.notice && cancelCtrl.notice.title.includes("未连接"));

  const busy = classifyError(Object.assign(new Error("Failed to open serial port"), { name: "NetworkError" }));
  assert.equal(busy.code, "PORT_BUSY");
});

test("confirmation is invalidated when device or file changes, and double-click cannot start duplicate write", async () => {
  const fw = await getV195();
  const port1 = makeMockPort();
  const port2 = makeMockPort({ pid: 0x1002 });
  let pickCount = 0;
  const vendor = createVendorMock({ md5Result: fw.validation.md5 });

  let nowMs = 1000;
  const ctrl = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: {
      async requestPort() {
        pickCount += 1;
        return pickCount === 1 ? port1 : port2;
      },
    },
    loadVendor: vendor.loader,
    sleep: async () => {},
    now: () => (nowMs += 200),
    timeouts: { rebootSettleMs: 0, probeMs: 1000 },
  });

  await ctrl.connectDevice();
  ctrl.setValidatedFirmware(fw.validation, fw.bytes);
  assert.equal(ctrl.state, State.Ready);
  assert.equal(ctrl.requestConfirmation(), true);
  assert.equal(ctrl.state, State.AwaitingConfirmation);

  // Unchecked board ack refuses start
  assert.equal(await ctrl.confirmAndFlash(false), false);
  assert.equal(ctrl.state, State.AwaitingConfirmation);
  assert.equal(vendor.calls.writeOpts, null);

  // Changing device invalidates confirmation
  await ctrl.connectDevice();
  assert.equal(ctrl.confirmBinding, null);
  assert.equal(ctrl.state, State.Ready);

  // Changing file invalidates confirmation
  assert.equal(ctrl.requestConfirmation(), true);
  ctrl.setValidatedFirmware(fw.validation, fw.bytes);
  assert.equal(ctrl.confirmBinding, null);
  assert.equal(ctrl.state, State.Ready);

  // Re-confirm and trigger concurrent double-click
  assert.equal(ctrl.requestConfirmation(), true);
  const [r1, r2] = await Promise.all([ctrl.confirmAndFlash(true), ctrl.confirmAndFlash(true)]);
  assert.equal(r1, true);
  assert.equal(r2, false, "second concurrent click must be ignored");
  assert.equal(ctrl.state, State.WrittenUnconfirmed);
});

test("hardware safety guards refuse SDM, wrong chip, flash encryption, wrong flash size, and mismatched partition before writeFlash", async () => {
  const fw = await getV195();
  const cases = [
    { name: "SDM", overrides: { secureDownloadMode: true }, expectedCode: "SECURITY_BLOCKED" },
    { name: "WrongChip", overrides: { chipId: 0 }, expectedCode: "DEVICE_MISMATCH" },
    { name: "FlashEncrypted", overrides: { flashCryptCnt: 1 }, expectedCode: "SECURITY_BLOCKED" },
    { name: "WrongFlashSize", overrides: { flashSize: "4MB" }, expectedCode: "DEVICE_MISMATCH" },
    {
      name: "WrongPartition",
      overrides: { readFlash: async () => new Uint8Array(PARTITION_SIZE).fill(0xFF) },
      expectedCode: "PARTITION_MISMATCH",
    },
  ];

  for (const c of cases) {
    const vendor = createVendorMock({ ...c.overrides, md5Result: fw.validation.md5 });
    const ctrl = new FlashController({
      env: { supported: true, code: "OK", reason: "" },
      serialApi: { async requestPort() { return makeMockPort(); } },
      loadVendor: vendor.loader,
      sleep: async () => {},
    });
    await ctrl.connectDevice();
    ctrl.setValidatedFirmware(fw.validation, fw.bytes);
    ctrl.requestConfirmation();
    const ok = await ctrl.confirmAndFlash(true);
    assert.equal(ok, false, `${c.name} must refuse`);
    assert.equal(ctrl.state, State.Error);
    assert.equal(ctrl.error.code, c.expectedCode, `${c.name} error code`);
    assert.equal(vendor.calls.writeOpts, null, `${c.name} must NEVER call writeFlash`);
    assert.ok(vendor.calls.disconnects >= 1, `${c.name} must clean up transport`);
  }
});

test("happy path writes fixed 0x10000 with eraseAll:false, keeps monotonic progress, verifies SPI_FLASH_MD5, falls back to no_reset, and reports honest Layer C status", async () => {
  const fw = await getV195();
  const seenStates = [];
  const seenWritePercents = [];
  let mainAttempts = 0;

  const vendor = createVendorMock({
    md5Result: fw.validation.md5,
    main: async (mode) => {
      mainAttempts += 1;
      if (mode === "default_reset") throw new Error("Failed to connect");
      return "ESP32-S3";
    },
  });

  let nowMs = 1000;
  const port = makeMockPort({ dsrReply: "\x1b[5;1R" });
  const ctrl = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: { async requestPort() { return port; } },
    loadVendor: vendor.loader,
    sleep: async () => {},
    now: () => (nowMs += 250),
    timeouts: { rebootSettleMs: 0, probeMs: 1000 },
    onUpdate: (snap) => {
      seenStates.push(snap.state);
      if (snap.state === State.Writing && snap.progress.percent !== null) {
        seenWritePercents.push(snap.progress.percent);
      }
    },
  });

  await ctrl.connectDevice();
  ctrl.setValidatedFirmware(fw.validation, fw.bytes);
  ctrl.requestConfirmation();
  const ok = await ctrl.confirmAndFlash(true);

  assert.equal(ok, true);
  assert.equal(mainAttempts, 2, "should fall back from default_reset to no_reset");
  assert.deepEqual(vendor.calls.mainModes, ["default_reset", "no_reset"]);
  assert.equal(vendor.calls.writeOpts.eraseAll, false);
  assert.equal(vendor.calls.writeOpts.fileArray.length, 1);
  assert.equal(vendor.calls.writeOpts.fileArray[0].address, APP_OFFSET);
  assert.equal(vendor.calls.writeOpts.flashMode, "keep");
  assert.equal(vendor.calls.writeOpts.flashFreq, "keep");
  assert.equal(vendor.calls.writeOpts.flashSize, "keep");
  assert.equal(vendor.calls.md5Args.addr, APP_OFFSET);
  assert.equal(vendor.calls.md5Args.size, fw.validation.paddedSize);
  assert.deepEqual(vendor.calls.afterModes, ["hard_reset"]);

  // Verify monotonic progress (400/1000 after 600/1000 must not decrease)
  for (let i = 1; i < seenWritePercents.length; i++) {
    assert.ok(seenWritePercents[i] >= seenWritePercents[i - 1], "write progress must be monotonic");
  }

  // Honest Layer C: default Local TTY responds to DSR but cannot prove version -> WrittenUnconfirmed
  assert.equal(ctrl.state, State.WrittenUnconfirmed);
  assert.ok(ctrl.notice.title.includes("待屏幕确认"));
  assert.equal(port.closedCount, 1, "DSR probe must close port cleanly");
  assert.ok(seenStates.includes(State.Verifying));
  assert.ok(seenStates.includes(State.CheckingApplication));
});

test("reboot with no DSR response (e.g. USB re-enumeration) honestly reports WrittenUnconfirmed without faking boot success", async () => {
  const fw = await getV195();
  const vendor = createVendorMock({ md5Result: fw.validation.md5 });
  const port = makeMockPort({ dsrReply: null });
  const ctrl = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: { async requestPort() { return port; } },
    loadVendor: vendor.loader,
    sleep: async () => {},
    timeouts: { rebootSettleMs: 0, probeMs: 100 },
  });
  await ctrl.connectDevice();
  ctrl.setValidatedFirmware(fw.validation, fw.bytes);
  ctrl.requestConfirmation();
  const ok = await ctrl.confirmAndFlash(true);
  assert.equal(ok, true);
  assert.equal(ctrl.state, State.WrittenUnconfirmed);
  assert.ok(ctrl.notice.title.includes("尚未自动确认设备启动"));
});

test("device MD5 mismatch, mid-write disconnect, and write inactivity timeout all fail explicitly and clean up", async () => {
  const fw = await getV195();

  // 1. Device MD5 mismatch
  const badMd5Vendor = createVendorMock({ md5Result: "00000000000000000000000000000000" });
  const ctrl1 = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: { async requestPort() { return makeMockPort(); } },
    loadVendor: badMd5Vendor.loader,
    sleep: async () => {},
  });
  await ctrl1.connectDevice();
  ctrl1.setValidatedFirmware(fw.validation, fw.bytes);
  ctrl1.requestConfirmation();
  assert.equal(await ctrl1.confirmAndFlash(true), false);
  assert.equal(ctrl1.state, State.Error);
  assert.equal(ctrl1.error.code, "VERIFY_FAILED");

  // 2. Mid-write disconnect
  const dropVendor = createVendorMock({
    writeFlash: async () => {
      throw new Error("The device has been lost (disconnected)");
    },
  });
  const ctrl2 = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: { async requestPort() { return makeMockPort(); } },
    loadVendor: dropVendor.loader,
    sleep: async () => {},
  });
  await ctrl2.connectDevice();
  ctrl2.setValidatedFirmware(fw.validation, fw.bytes);
  ctrl2.requestConfirmation();
  assert.equal(await ctrl2.confirmAndFlash(true), false);
  assert.equal(ctrl2.state, State.Error);
  assert.equal(ctrl2.error.code, "DISCONNECTED");
  assert.ok(ctrl2.error.detail.includes("应用分区可能不完整"));
  assert.ok(dropVendor.calls.disconnects >= 1);

  // 3. Write inactivity timeout
  const stallVendor = createVendorMock({
    writeFlash: () => new Promise(() => {}), // never resolves
  });
  const ctrl3 = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: { async requestPort() { return makeMockPort(); } },
    loadVendor: stallVendor.loader,
    sleep: async () => {},
    timeouts: { writeInactivityMs: 40 },
  });
  await ctrl3.connectDevice();
  ctrl3.setValidatedFirmware(fw.validation, fw.bytes);
  ctrl3.requestConfirmation();
  assert.equal(await ctrl3.confirmAndFlash(true), false);
  assert.equal(ctrl3.state, State.Error);
  assert.equal(ctrl3.error.code, "WRITE_TIMEOUT");
  assert.ok(stallVendor.calls.disconnects >= 1);
});

test("diagnostic log enforces bounded line count (<= 200) and byte limit (<= 32 KiB)", () => {
  const ctrl = new FlashController({
    env: { supported: true, code: "OK", reason: "" },
  });
  for (let i = 0; i < 350; i++) {
    ctrl.appendLog(`line-${i} ${"x".repeat(120)}`);
  }
  assert.ok(ctrl.logs.length <= 200);
  assert.ok(ctrl.getLogText().length <= 32 * 1024);
});
