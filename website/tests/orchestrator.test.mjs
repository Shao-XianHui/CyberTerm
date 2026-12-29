import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { fileURLToPath } from "node:url";

import { PARTITION_SIZE } from "../js/firmware.js";
import {
  ESP32S3_REGS,
  RWDT_RESET_PARAMS,
} from "../js/core/esp32s3-constants.js";
import {
  OrchestratorState,
  WebFlashOrchestrator,
} from "../js/core/orchestrator.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const v195Path = path.resolve(__dirname, "..", "..", "build", "CyberTerm-V1.9.5.bin");
const v195Bytes = new Uint8Array(fs.readFileSync(v195Path));

function buildCanonicalMonoPartitionTable() {
  const entries = [
    { type: 0x01, subtype: 0x02, offset: 0x9000, size: 0x5000, label: "nvs" },
    { type: 0x01, subtype: 0x00, offset: 0xe000, size: 0x2000, label: "otadata" },
    { type: 0x00, subtype: 0x10, offset: 0x10000, size: 0x300000, label: "app0" },
    { type: 0x00, subtype: 0x11, offset: 0x310000, size: 0x300000, label: "app1" },
    { type: 0x01, subtype: 0x81, offset: 0x610000, size: 0x9e0000, label: "ffat" },
    { type: 0x01, subtype: 0x03, offset: 0xff0000, size: 0x10000, label: "coredump" },
  ];
  const buf = new Uint8Array(PARTITION_SIZE);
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
  return buf;
}

function createFakeSerialEnv() {
  const listeners = { connect: new Set(), disconnect: new Set() };
  let requestQueue = [];
  let authorizedPorts = [];
  return {
    addEventListener(type, fn) {
      listeners[type]?.add(fn);
    },
    removeEventListener(type, fn) {
      listeners[type]?.delete(fn);
    },
    emit(type, port) {
      for (const fn of listeners[type] || []) fn({ target: port });
    },
    queueRequestPort(...items) {
      requestQueue.push(...items);
    },
    setAuthorized(ports) {
      authorizedPorts = [...ports];
    },
    async getPorts() {
      return [...authorizedPorts];
    },
    async requestPort() {
      if (!requestQueue.length) {
        throw Object.assign(new Error("No port selected"), { name: "NotFoundError" });
      }
      const next = requestQueue.shift();
      if (next instanceof Error) throw next;
      return next;
    },
  };
}

function createMockPort({ mode = "app", dsrReply = "\x1b[5;1R", onOpen, onSetSignals } = {}) {
  let open = false;
  return {
    mode,
    getInfo: () => ({ usbVendorId: 0x303a, usbProductId: 0x1001 }),
    open: async (opts) => {
      if (onOpen) await onOpen(opts);
      open = true;
    },
    close: async () => {
      open = false;
    },
    setSignals: async (sig) => {
      if (onSetSignals) await onSetSignals(sig);
    },
    writable: {
      getWriter: () => ({
        write: async () => {},
        releaseLock: () => {},
      }),
    },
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
    get isOpen() {
      return open;
    },
  };
}

function createMockVendor({
  mac = "44:b1:76:a3:2c:08",
  partitionBytes = buildCanonicalMonoPartitionTable(),
  failWriteMidway = false,
  badMd5 = false,
  serialEnv = null,
  onRwdtEnable = null,
} = {}) {
  const calls = {
    disconnects: 0,
    writeFlashOpts: null,
    writes: [],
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
      this.IS_STUB = false;
      this.secureDownloadMode = false;
      this.syncStubDetected = false;
      this.regs = new Map([
        [ESP32S3_REGS.UARTDEV_BUF_NO, 4],
        [ESP32S3_REGS.RTC_CNTL_OPTION1_REG, 0x00000001],
        [ESP32S3_REGS.GPIO_STRAP_REG, 0x00000023],
        [ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG, 0x3807fe00],
        [ESP32S3_REGS.RTC_CNTL_WDTCONFIG1_REG, 0x000109a0],
        [ESP32S3_REGS.RTC_CNTL_SWD_CONF_REG, 0x84b00000],
      ]);
      this.lastWritten = null;
    }
    async openAndSync(mode) {
      assert.equal(mode, "no_reset");
      if (this.transport.port.mode !== "rom") {
        throw new Error("Failed to connect with the device");
      }
    }
    async identifyChip() {
      return {
        CHIP_NAME: "ESP32-S3",
        readMac: async () => mac,
      };
    }
    applyDetectedChip(chip) {
      this.chip = chip;
    }
    async getChipId() {
      return 9;
    }
    async getSecurityInfo() {
      return { flags: 0, flashCryptCnt: 0, chipId: 9, parsedFlags: { SECURE_DOWNLOAD_ENABLE: false } };
    }
    async readReg(addr) {
      return this.regs.get(addr) ?? 0;
    }
    async writeReg(addr, value, mask = 0xffffffff) {
      calls.writes.push({ addr, value, mask });
      const old = this.regs.get(addr) ?? 0;
      const next = ((old & ~mask) | (value & mask)) >>> 0;
      this.regs.set(addr, next);
      if (addr === ESP32S3_REGS.RTC_CNTL_OPTION1_REG && (next & 1) === 0) {
        this.regs.set(ESP32S3_REGS.GPIO_STRAP_REG, 0x0000002b);
      }
      if (addr === ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG && next === RWDT_RESET_PARAMS.CONFIG0_VALUE) {
        if (onRwdtEnable) onRwdtEnable(this.transport.port);
      }
    }
    async runStub() {
      this.IS_STUB = true;
    }
    async detectFlashSize() {
      return "16MB";
    }
    async readFlash(offset, size) {
      if (offset === 0x8000) return partitionBytes;
      if (offset === 0x10000) return (this.lastWritten || v195Bytes).subarray(0, size);
      return new Uint8Array(size);
    }
    async writeFlash(opts) {
      calls.writeFlashOpts = opts;
      const data = opts.fileArray[0].data;
      opts.reportProgress(0, Math.floor(data.length / 2), data.length);
      if (failWriteMidway) {
        if (serialEnv) serialEnv.emit("disconnect", this.transport.port);
        throw new Error("USB device lost");
      }
      this.lastWritten = data;
      opts.reportProgress(0, data.length, data.length);
    }
    async flashMd5sum(_addr, len) {
      if (badMd5) return "00000000000000000000000000000000";
      const src = this.lastWritten || v195Bytes;
      const padded = new Uint8Array(len);
      padded.fill(0xff);
      padded.set(src, 0);
      return crypto.createHash("md5").update(padded).digest("hex");
    }
  }

  return {
    calls,
    loadVendor: async () => ({ Transport: MockTransport, ESPLoader: MockESPLoader }),
  };
}

test("E2E Happy Path (First Visit): Running App -> 1200 bps -> AwaitingRomReauth -> Flash -> MD5 -> RTS Reset -> Reconnect -> DSR -> Success", async () => {
  const serialEnv = createFakeSerialEnv();
  const vendor = createMockVendor({ serialEnv });

  const pApp1 = createMockPort({
    mode: "app",
    onOpen: async (opts) => {
      if (opts.baudRate === 1200) {
        setTimeout(() => serialEnv.emit("disconnect", pApp1), 10);
        throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
      }
    },
  });
  const pAppReconnected = createMockPort({ mode: "app", dsrReply: "\x1b[5;1R" });
  const pRom = createMockPort({
    mode: "rom",
    onSetSignals: async (sig) => {
      if (sig.requestToSend === false) {
        setTimeout(() => serialEnv.emit("disconnect", pRom), 10);
        setTimeout(() => serialEnv.emit("connect", pAppReconnected), 30);
      }
    },
  });

  serialEnv.queueRequestPort(pApp1, pRom);

  const orch = new WebFlashOrchestrator({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: serialEnv,
    loadVendor: vendor.loadVendor,
    sleep: async (ms) => new Promise((r) => setTimeout(r, Math.min(ms, 20))),
    timings: {
      touch1200DisconnectTimeoutMs: 120,
      romReenumWaitMs: 120,
      reconnectDebounceMs: 25,
      rtsPulseMs: 5,
      rtsDisconnectTimeoutMs: 150,
      appReconnectTimeoutMs: 300,
    },
  });

  // 1. User selects firmware V1.9.5
  const fwRes = await orch.selectFirmwareBytes(v195Bytes, "CyberTerm-V1.9.5.bin");
  assert.equal(fwRes.ok, true);

  // 2. User connects running device -> enters AwaitingRomReauth
  await orch.connectDevice();
  assert.equal(orch.state, OrchestratorState.AwaitingRomReauth);

  // 3. User authorizes ROM port -> Verified & ReadyToFlash (single open session!)
  await orch.authorizeRomPort();
  assert.equal(orch.state, OrchestratorState.ReadyToFlash);
  assert.equal(orch.romIdentity.colonMac, "44:b1:76:a3:2c:08");

  // 4. User confirms & flashes -> RTS HardReset -> Reconnect -> DSR OK -> Success
  assert.equal(orch.requestFlashConfirmation(), true);
  assert.equal(orch.state, OrchestratorState.AwaitingConfirm);

  const flashed = await orch.confirmAndFlash(true);
  assert.equal(flashed, true);
  assert.equal(orch.state, OrchestratorState.Success);
  assert.equal(orch.lastResetResult.method, "rts_hard_reset");
  assert.equal(vendor.calls.writeFlashOpts.eraseAll, false);
  assert.equal(vendor.calls.writeFlashOpts.fileArray[0].address, 0x10000);
  orch.destroy();
});

test("E2E Repeat Visit + RWDT Fallback + No DSR Reply honestly yields WrittenUnconfirmed (never fakes Success)", async () => {
  const serialEnv = createFakeSerialEnv();
  const pAppFinal = createMockPort({ mode: "app", dsrReply: null }); // Silent app -> must yield WrittenUnconfirmed
  const pTransientUsj = createMockPort({ mode: "rom" });

  const vendor = createMockVendor({
    serialEnv,
    onRwdtEnable: (romPort) => {
      setTimeout(() => serialEnv.emit("disconnect", romPort), 10);
      // Simulate B-02b-3b-2 68ms transient USJ pulse before final COM11 settles
      setTimeout(() => serialEnv.emit("connect", pTransientUsj), 25);
      setTimeout(() => serialEnv.emit("disconnect", pTransientUsj), 45);
      setTimeout(() => serialEnv.emit("connect", pAppFinal), 60);
    },
  });

  // RTS signals do NOT disconnect -> forces controlled single RWDT fallback
  const pRomAuto = createMockPort({ mode: "rom", onSetSignals: async () => {} });
  const pApp1 = createMockPort({
    mode: "app",
    onOpen: async (opts) => {
      if (opts.baudRate === 1200) {
        setTimeout(() => serialEnv.emit("disconnect", pApp1), 10);
        setTimeout(() => serialEnv.emit("connect", pRomAuto), 25);
        throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
      }
    },
  });

  serialEnv.queueRequestPort(pApp1);

  const orch = new WebFlashOrchestrator({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: serialEnv,
    loadVendor: vendor.loadVendor,
    sleep: async (ms) => new Promise((r) => setTimeout(r, Math.min(ms, 20))),
    timings: {
      touch1200DisconnectTimeoutMs: 120,
      romReenumWaitMs: 200,
      reconnectDebounceMs: 40,
      rtsPulseMs: 5,
      rtsDisconnectTimeoutMs: 40,
      rwdtDisconnectTimeoutMs: 180,
      appReconnectTimeoutMs: 400,
    },
  });

  await orch.selectFirmwareBytes(v195Bytes, "CyberTerm-V1.9.5.bin");
  await orch.connectDevice();

  // Persistent grant auto-captured ROM port -> zero second popup!
  assert.equal(orch.state, OrchestratorState.ReadyToFlash);
  orch.requestFlashConfirmation();
  await orch.confirmAndFlash(true);

  assert.equal(orch.lastResetResult.method, "rtc_wdt_reset");
  assert.equal(orch.state, OrchestratorState.WrittenUnconfirmed);
  orch.destroy();
});

test("E2E Error Paths: 1200 bps bounce, mid-flash disconnect, MD5 mismatch, and tricolor board guard all stop safely", async () => {
  // 1. 1200 bps bounce-back to running app (B-02b-3b-2 Attempt 1 scenario)
  const serialBounce = createFakeSerialEnv();
  const pBouncedApp = createMockPort({ mode: "app" }); // rejects ROM SYNC
  const pAppStart = createMockPort({
    mode: "app",
    onOpen: async (opts) => {
      if (opts.baudRate === 1200) {
        setTimeout(() => serialBounce.emit("disconnect", pAppStart), 10);
        setTimeout(() => serialBounce.emit("connect", pBouncedApp), 25);
        throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
      }
    },
  });
  serialBounce.queueRequestPort(pAppStart);
  const vendorBounce = createMockVendor();
  const orchBounce = new WebFlashOrchestrator({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: serialBounce,
    loadVendor: vendorBounce.loadVendor,
    sleep: async () => {},
    timings: { touch1200DisconnectTimeoutMs: 80, romReenumWaitMs: 150, reconnectDebounceMs: 20 },
  });
  await orchBounce.connectDevice();
  assert.equal(orchBounce.state, OrchestratorState.Error);
  assert.equal(orchBounce.error.code, "BOOTLOADER_BOUNCE");
  orchBounce.destroy();

  // 2. Mid-flash disconnect cleans up and reports DISCONNECTED
  const serialMid = createFakeSerialEnv();
  const pRomMid = createMockPort({ mode: "rom" });
  serialMid.queueRequestPort(pRomMid);
  const vendorMid = createMockVendor({ serialEnv: serialMid, failWriteMidway: true });
  const orchMid = new WebFlashOrchestrator({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: serialMid,
    loadVendor: vendorMid.loadVendor,
    sleep: async () => {},
  });
  await orchMid.selectFirmwareBytes(v195Bytes, "CyberTerm-V1.9.5.bin");
  await orchMid.connectDevice();
  assert.equal(orchMid.state, OrchestratorState.ReadyToFlash);
  orchMid.requestFlashConfirmation();
  await orchMid.confirmAndFlash(true);
  assert.equal(orchMid.state, OrchestratorState.Error);
  assert.equal(orchMid.error.code, "DISCONNECTED");
  assert.equal(orchMid.sessionManager.sessionLocked, false);
  orchMid.destroy();

  // 3. MD5 mismatch fails explicitly and does NOT reset
  const serialMd5 = createFakeSerialEnv();
  const pRomMd5 = createMockPort({ mode: "rom" });
  serialMd5.queueRequestPort(pRomMd5);
  const vendorMd5 = createMockVendor({ badMd5: true });
  const orchMd5 = new WebFlashOrchestrator({
    env: { supported: true, code: "OK", reason: "" },
    serialApi: serialMd5,
    loadVendor: vendorMd5.loadVendor,
    sleep: async () => {},
  });
  await orchMd5.selectFirmwareBytes(v195Bytes, "CyberTerm-V1.9.5.bin");
  await orchMd5.connectDevice();
  orchMd5.requestFlashConfirmation();
  await orchMd5.confirmAndFlash(true);
  assert.equal(orchMd5.state, OrchestratorState.Error);
  assert.equal(orchMd5.error.code, "VERIFY_FAILED");
  assert.equal(orchMd5.lastResetResult, null);
  orchMd5.destroy();

  // 4. Cross-board guard: selecting monochrome firmware on tricolor profile is refused
  const orchTri = new WebFlashOrchestrator({
    env: { supported: true, code: "OK", reason: "" },
    initialBoardId: "rlcd42-tricolor",
  });
  const triFw = await orchTri.selectFirmwareBytes(v195Bytes, "CyberTerm-V1.9.5.bin");
  assert.equal(triFw.ok, false);
  assert.equal(triFw.code, "BOARD_FIRMWARE_MISMATCH");
  orchTri.destroy();
});
