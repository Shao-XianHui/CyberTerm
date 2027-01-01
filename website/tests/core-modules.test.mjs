import { FlashEngine } from "../js/core/flash-engine.js";
import test from "node:test";
import assert from "node:assert/strict";

import {
  ESP32S3_REGS,
  ROM_BUF_NO,
  RWDT_RESET_PARAMS,
} from "../js/core/esp32s3-constants.js";
import {
  DeviceManager,
  classifyUsbPortInfo,
  formatColonMac,
  normalizeMac,
} from "../js/core/device-manager.js";
import { SerialSessionManager } from "../js/core/serial-session-manager.js";
import { ResetManager } from "../js/core/reset-manager.js";
import { BootloaderManager } from "../js/core/bootloader-manager.js";

function createFakeSerialApi() {
  const listeners = { connect: new Set(), disconnect: new Set() };
  let authorized = [];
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
    async getPorts() {
      return [...authorized];
    },
    setAuthorized(ports) {
      authorized = [...ports];
    },
    async requestPort() {
      if (!authorized.length) throw Object.assign(new Error("No port selected"), { name: "NotFoundError" });
      return authorized[0];
    },
  };
}

function createFakePort({ vid = 0x303a, pid = 0x1001, onOpen, onClose, onSetSignals } = {}) {
  return {
    getInfo: () => ({ usbVendorId: vid, usbProductId: pid }),
    open: async (opts) => (onOpen ? onOpen(opts) : undefined),
    close: async () => (onClose ? onClose() : undefined),
    setSignals: async (sig) => (onSetSignals ? onSetSignals(sig) : undefined),
  };
}

test("DeviceManager normalizes cross-mode MACs and fails closed on cross-board mismatch", () => {
  assert.equal(normalizeMac("44B176A32C08"), "44b176a32c08");
  assert.equal(normalizeMac("44:B1:76:A3:2C:08"), "44b176a32c08");
  assert.equal(formatColonMac("44B176A32C08"), "44:b1:76:a3:2c:08");

  const usb = classifyUsbPortInfo({ usbVendorId: 0x303a, usbProductId: 0x1001 });
  assert.equal(usb.isSharedS3Pid, true);
  assert.equal(usb.modeHint, "unknown_requires_probe");

  const dm = new DeviceManager("rlcd42-mono");
  const first = dm.verifyAndAnchorRomIdentity({ chipId: 9, baseMac: "44:b1:76:a3:2c:08" });
  assert.equal(first.ok, true);
  assert.equal(first.canonicalMac, "44b176a32c08");

  // Switching physical board to tricolor MAC must fail closed
  const mismatch = dm.verifyAndAnchorRomIdentity({ chipId: 9, baseMac: "e8:f6:0a:a7:a1:b8" });
  assert.equal(mismatch.ok, false);
  assert.equal(mismatch.code, "DEVICE_MISMATCH");

  // Unified app0 layout, separate legacy profiles and target identities.
  const monoProfile = dm.getBoardProfile();
  const tri = dm.setBoardProfile("rlcd42-tricolor");
  assert.equal(tri.id, "rlcd42-tricolor");
  for (const profile of [monoProfile, tri]) {
    assert.equal(profile.slotLabel, "app0");
    assert.equal(profile.slotSize, 4 * 1024 * 1024);
    assert.equal(profile.appMaxSize, profile.slotSize);
    assert.equal(profile.appOffset, 0x10000);
    assert.equal(profile.expectedPartitionSha256, "fa6af7e15a821c0a02e7652837367638dce3574475e03b625c08ab6014457600");
  }
  assert.equal(tri.legacy.slotLabel, "factory");
  assert.equal(tri.legacy.slotSize, 8 * 1024 * 1024);
  assert.equal(monoProfile.legacy.slotSize, 3 * 1024 * 1024);
  assert.notEqual(tri.legacy.expectedPartitionSha256, monoProfile.legacy.expectedPartitionSha256);
});

test("SerialSessionManager blocks mid-session close and handles non-=== reconnect + RWDT transient bounce debounce", async () => {
  const api = createFakeSerialApi();
  const ssm = new SerialSessionManager({ serialApi: api });
  const p1 = createFakePort();
  api.setAuthorized([p1]);
  await ssm.requestEspressifPort();

  // Mid-flash close-guard (prevents Windows usbser.sys implicit close-reset)
  ssm.lockSession("flashing");
  await assert.rejects(
    () => ssm.safeClosePort(p1),
    (err) => err.code === "SESSION_LOCKED_NO_CLOSE"
  );
  // Force release after hardware disconnect is allowed
  await ssm.safeClosePort(p1, { forceReleaseAfterDisconnect: true });
  ssm.unlockSession();

  // Simulate B-02b-3b-2: 68 ms transient P3 pulse then settled P4 (P4 !== P1)
  const p3Transient = createFakePort();
  const p4Settled = createFakePort();
  const waitPromise = ssm.waitForStableReconnect({
    excludePorts: [p1],
    timeoutMs: 600,
    debounceMs: 80,
  });

  setTimeout(() => api.emit("connect", p3Transient), 10);
  setTimeout(() => api.emit("disconnect", p3Transient), 40);
  setTimeout(() => api.emit("connect", p4Settled), 60);

  const res = await waitPromise;
  assert.equal(res.ok, true);
  assert.equal(res.port, p4Settled);
  assert.notEqual(res.port, p1);
  assert.equal(res.transientBounceCount, 1);
  ssm.destroy();
});

test("BootloaderManager treats NetworkError + disconnect as valid 1200 bps touch and detects true PORT_BUSY", async () => {
  const api = createFakeSerialApi();
  const ssm = new SerialSessionManager({ serialApi: api });
  const dm = new DeviceManager("rlcd42-mono");
  const bm = new BootloaderManager({
    sessionManager: ssm,
    deviceManager: dm,
    timings: {
      touch1200DisconnectTimeoutMs: 120,
      romReenumWaitMs: 220,
      reconnectDebounceMs: 30,
    },
  });

  // Case 1: B-02b-1 real Windows behavior — open(1200) throws NetworkError, then disconnect fires, first visit needs reauth
  const pApp1 = createFakePort({
    onOpen: async () => {
      setTimeout(() => api.emit("disconnect", pApp1), 15);
      throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
    },
  });
  const r1 = await bm.trigger1200BpsTouch(pApp1);
  assert.equal(r1.status, "AWAITING_ROM_REAUTH");
  assert.equal(r1.disconnectObserved, true);

  // Case 2: B-02b-3b-2 persistent grant — auto-connects new ROM port P2 without popup
  const pApp2 = createFakePort({
    onOpen: async () => {
      setTimeout(() => api.emit("disconnect", pApp2), 10);
      setTimeout(() => api.emit("connect", pRomAuto), 30);
      throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
    },
  });
  const pRomAuto = createFakePort();
  const r2 = await bm.trigger1200BpsTouch(pApp2);
  assert.equal(r2.status, "AUTO_ROM_CANDIDATE");
  assert.equal(r2.romPort, pRomAuto);

  // Case 3: True PORT_BUSY — open(1200) throws NetworkError and NO disconnect occurs
  const pBusy = createFakePort({
    onOpen: async () => {
      throw Object.assign(new Error("Failed to open serial port."), { name: "NetworkError" });
    },
  });
  const r3 = await bm.trigger1200BpsTouch(pBusy);
  assert.equal(r3.status, "PORT_BUSY");
  assert.equal(r3.disconnectObserved, false);

  ssm.destroy();
});

test("ResetManager clears OPTION1[0] and executes primary RTS HardReset without touching WDT", async () => {
  const api = createFakeSerialApi();
  const ssm = new SerialSessionManager({ serialApi: api });
  const rm = new ResetManager({
    sessionManager: ssm,
    sleep: async () => {},
    timings: { rtsPulseMs: 1, rtsDisconnectTimeoutMs: 150, rwdtDisconnectTimeoutMs: 150 },
  });

  const regs = new Map([
    [ESP32S3_REGS.RTC_CNTL_OPTION1_REG, 0x00000001],
    [ESP32S3_REGS.GPIO_STRAP_REG, 0x00000023],
  ]);
  const signals = [];
  const pRom = createFakePort({
    onSetSignals: async (sig) => {
      signals.push(sig);
      if (sig.requestToSend === false) {
        setTimeout(() => api.emit("disconnect", pRom), 10);
      }
    },
  });

  const fakeLoader = {
    readReg: async (addr) => regs.get(addr) ?? 0,
    writeReg: async (addr, value, mask) => {
      const old = regs.get(addr) ?? 0;
      const next = ((old & ~mask) | (value & mask)) >>> 0;
      regs.set(addr, next);
      if (addr === ESP32S3_REGS.RTC_CNTL_OPTION1_REG && (next & 1) === 0) {
        // Real silicon behavior proven in B-02b-3a: GPIO_STRAP[3] immediately restores 0x23 -> 0x2b
        regs.set(ESP32S3_REGS.GPIO_STRAP_REG, 0x0000002b);
      }
    },
  };

  const res = await rm.exitRomAndReset({
    loader: fakeLoader,
    romPort: pRom,
    uartdevBufNo: ROM_BUF_NO.USB_SERIAL_JTAG,
  });
  assert.equal(res.ok, true);
  assert.equal(res.method, "rts_hard_reset");
  assert.equal(res.optionAfterHex, "0x00000000");
  assert.equal(res.strapAfterHex, "0x0000002b");
  assert.equal(res.writeAuditLog.length, 1);
  assert.deepEqual(signals, [
    { dataTerminalReady: false, requestToSend: true },
    { dataTerminalReady: false, requestToSend: false },
  ]);
  ssm.destroy();
});

test("ResetManager falls back ONCE to ESP-IDF v5.4.1 RWDT sequence when RTS fails to disconnect", async () => {
  const api = createFakeSerialApi();
  const ssm = new SerialSessionManager({ serialApi: api });
  const rm = new ResetManager({
    sessionManager: ssm,
    sleep: async () => {},
    timings: { rtsPulseMs: 1, rtsDisconnectTimeoutMs: 40, rwdtDisconnectTimeoutMs: 150 },
  });

  const regs = new Map([
    [ESP32S3_REGS.RTC_CNTL_OPTION1_REG, 0x00000001],
    [ESP32S3_REGS.GPIO_STRAP_REG, 0x00000023],
    [ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG, 0x3807fe00],
    [ESP32S3_REGS.RTC_CNTL_WDTCONFIG1_REG, 0x000109a0],
  ]);

  // RTS signals do NOT disconnect this port (simulating stripped flow-control hub)
  const pRom = createFakePort({ onSetSignals: async () => {} });

  const fakeLoader = {
    readReg: async (addr) => regs.get(addr) ?? 0,
    writeReg: async (addr, value, mask) => {
      const old = regs.get(addr) ?? 0;
      const next = ((old & ~mask) | (value & mask)) >>> 0;
      regs.set(addr, next);
      if (addr === ESP32S3_REGS.RTC_CNTL_OPTION1_REG && (next & 1) === 0) {
        regs.set(ESP32S3_REGS.GPIO_STRAP_REG, 0x0000002b);
      }
      if (addr === ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG && next === RWDT_RESET_PARAMS.CONFIG0_VALUE) {
        setTimeout(() => api.emit("disconnect", pRom), 15);
      }
    },
  };

  const res = await rm.exitRomAndReset({
    loader: fakeLoader,
    romPort: pRom,
    uartdevBufNo: ROM_BUF_NO.USB_SERIAL_JTAG,
  });
  assert.equal(res.ok, true);
  assert.equal(res.method, "rtc_wdt_reset");
  assert.equal(res.disconnectedWhileOpen, true);
  assert.equal(res.writeAuditLog.length, 6);
  assert.equal(res.writeAuditLog[0].addressHex, "0x6000812c");
  assert.equal(res.writeAuditLog[1].valueHex, "0x50d83aa1");
  assert.equal(res.writeAuditLog[2].valueHex, "0x000007d0");
  assert.equal(res.writeAuditLog[3].valueHex, "0xc0012114");
  assert.equal(res.writeAuditLog[4].valueHex, "0x80000000");
  assert.equal(res.writeAuditLog[5].valueHex, "0x00000000");
  ssm.destroy();
});

test("Unified OTA selection requires the same app0 signature as FlashDirect", async () => {
  const engine = new FlashEngine();
  const boot = new Uint8Array(8192).fill(255);
  boot.set([1, 0, 0, 0]);
  boot.set([0x9a, 0x98, 0x43, 0x47], 28);
  boot.fill(0, 4096, 4100);
  let data = boot;
  engine.loader = { async readFlash(offset, size) {
    assert.equal(offset, 0xe000);
    assert.equal(size, 8192);
    return data;
  } };
  await engine.verifyUnifiedBootSelection();
  for (const offset of [0, 24, 28, 4096, 4120, 4127]) {
    data = boot.slice();
    data[offset] ^= 1;
    await assert.rejects(engine.verifyUnifiedBootSelection(), { code: "OTA_SELECTION_UNKNOWN" });
  }
  data = boot.slice(0, 8191);
  await assert.rejects(engine.verifyUnifiedBootSelection(), { code: "OTA_SELECTION_UNKNOWN" });
});
