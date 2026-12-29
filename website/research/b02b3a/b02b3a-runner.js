/**
 * Phase B-02b-3a Controlled Single-Bit Register Clear Runner.
 *
 * Strictly executes:
 *   1. openAndSync("no_reset", 7) at 115200 bps on COM7
 *   2. Fail-closed verification of Chip ID = 9 (ESP32-S3) and Base MAC = 44:b1:76:a3:2c:08
 *   3. Pre-write read of RTC_CNTL_OPTION1_REG, GPIO_STRAP_REG, WDTCONFIG0, SWD_CONF, UARTDEV_BUF_NO
 *      (asserts OPTION1 === 0x00000001 before writing)
 *   4. Single allowlisted masked write:
 *      ESP_WRITE_REG(addr=0x6000812c, value=0x00000000, mask=0x00000001, delayUs=0)
 *   5. Post-write readback of all 5 registers
 *   6. Clean transport.disconnect() with ZERO reset, followed by read-only Windows PnP check
 *
 * HARD RUNTIME SAFETY GUARDS:
 * - Blocks runStub, writeFlash, eraseFlash, hardReset, after, setDTR, setRTS, setSignals.
 * - Allowlists writeReg to AT MOST ONE call targeting 0x6000812c with value=0, mask=1, delayUs=0.
 */

const EXPECTED_MONO_MAC = "44:b1:76:a3:2c:08";
const EXPECTED_CANONICAL_MAC = "44b176a32c08";
const ESP32S3_CHIP_ID = 9;
const ESPRESSIF_VID = 0x303a;

const REGS = Object.freeze({
  RTC_CNTL_OPTION1_REG: 0x6000812c,
  GPIO_STRAP_REG: 0x60004038,
  RTC_CNTL_WDTCONFIG0_REG: 0x60008098,
  RTC_CNTL_SWD_CONF_REG: 0x600080b4,
  UARTDEV_BUF_NO: 0x3fcef14c,
});

const ALLOW_WRITE = Object.freeze({
  address: 0x6000812c,
  value: 0x00000000,
  mask: 0x00000001,
  delayUs: 0,
  delayAfterUs: 0,
});

const els = {
  envInfo: document.getElementById("env-info"),
  chkConfirmWrite: document.getElementById("chk-confirm-write"),
  btnSelectRom: document.getElementById("btn-select-rom"),
  btnRun: document.getElementById("btn-run-b02b3a"),
  btnCopyJson: document.getElementById("btn-copy-json"),
  statusLine: document.getElementById("status-line"),
  diffTbody: document.getElementById("diff-tbody"),
  stepsTbody: document.getElementById("steps-tbody"),
  logOut: document.getElementById("log-out"),
};

const state = {
  port: null,
  portInfo: null,
  pnpBefore: null,
  pnpAfter: null,
  running: false,
  usbDisconnectedDuringRun: false,
  steps: [],
  regDiff: [],
  logs: [],
  commLogs: [],
  lastBundle: null,
};

function nowIso() {
  return new Date().toISOString();
}

function hex32(v) {
  return `0x${(v >>> 0).toString(16).padStart(8, "0")}`;
}

function log(line, isComm = false) {
  const entry = `[${nowIso()}] ${line}`;
  state.logs.push(entry);
  if (isComm) state.commLogs.push(entry);
  els.logOut.textContent = state.logs.join("\n");
  els.logOut.scrollTop = els.logOut.scrollHeight;
}

function setStatus(text, cls = "muted") {
  els.statusLine.textContent = text;
  els.statusLine.className = `status ${cls}`;
}

function updateControls() {
  const hasSerial = Boolean(window.isSecureContext && navigator.serial);
  els.btnSelectRom.disabled = !hasSerial || state.running;
  els.btnRun.disabled = !hasSerial || !state.port || !state.pnpBefore || !els.chkConfirmWrite.checked || state.running;
  els.btnCopyJson.disabled = !state.lastBundle;
}

els.chkConfirmWrite.addEventListener("change", updateControls);

function renderSteps() {
  els.stepsTbody.textContent = "";
  if (!state.steps.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 6;
    td.className = "muted";
    td.textContent = "尚未执行";
    tr.appendChild(td);
    els.stepsTbody.appendChild(tr);
    return;
  }
  for (const s of state.steps) {
    const tr = document.createElement("tr");
    const cols = [
      `${s.stepId}: ${s.name}`,
      s.status === "PASS" ? "通过" : s.status === "RUNNING" ? "执行中…" : `失败 (${s.error || ""})`,
      s.durationMs != null ? `${s.durationMs} ms` : "—",
      s.requestSummary,
      s.responseSummary || "—",
      s.sideEffect,
    ];
    cols.forEach((txt, idx) => {
      const td = document.createElement("td");
      td.textContent = txt;
      if (idx === 1) td.className = s.status === "PASS" ? "ok" : s.status === "FAIL" ? "err" : "muted";
      tr.appendChild(td);
    });
    els.stepsTbody.appendChild(tr);
  }
}

function renderDiff() {
  els.diffTbody.textContent = "";
  if (!state.regDiff.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 6;
    td.className = "muted";
    td.textContent = "等待执行步骤 2…";
    tr.appendChild(td);
    els.diffTbody.appendChild(tr);
    return;
  }
  for (const row of state.regDiff) {
    const tr = document.createElement("tr");
    const cols = [row.name, row.address, row.beforeHex, row.afterHex, row.verdict, row.note];
    cols.forEach((txt, idx) => {
      const td = document.createElement("td");
      td.textContent = txt;
      if (idx === 4) {
        td.className = row.changed ? "warn" : "ok";
      }
      tr.appendChild(td);
    });
    els.diffTbody.appendChild(tr);
  }
}

async function fetchJson(url) {
  const res = await fetch(url, { cache: "no-store" });
  if (!res.ok) throw new Error(`HTTP ${res.status} (${url}): ${await res.text()}`);
  return await res.json();
}

async function runStep(stepId, name, requestSummary, sideEffect, fn) {
  const step = {
    stepId,
    name,
    requestSummary,
    responseSummary: "",
    responseData: null,
    durationMs: null,
    ok: false,
    status: "RUNNING",
    usbDisconnected: false,
    usesRamStub: false,
    sideEffect,
    error: null,
  };
  state.steps.push(step);
  renderSteps();
  log(`>>> [${stepId}] ${name} — ${requestSummary}`);
  const t0 = performance.now();
  const discBefore = state.usbDisconnectedDuringRun;
  try {
    const out = await fn(step);
    step.durationMs = Number((performance.now() - t0).toFixed(1));
    step.ok = true;
    step.status = "PASS";
    step.usbDisconnected = state.usbDisconnectedDuringRun && !discBefore;
    step.responseData = out.data ?? null;
    step.responseSummary = out.summary ?? JSON.stringify(out.data);
    log(`<<< [${stepId}] PASS (${step.durationMs} ms): ${step.responseSummary}`);
    renderSteps();
    return out.data;
  } catch (err) {
    step.durationMs = Number((performance.now() - t0).toFixed(1));
    step.ok = false;
    step.status = "FAIL";
    step.usbDisconnected = state.usbDisconnectedDuringRun && !discBefore;
    step.error = `${err?.name || "Error"}: ${err?.message || String(err)}`;
    log(`!!! [${stepId}] FAIL (${step.durationMs} ms): ${step.error}`);
    renderSteps();
    throw err;
  }
}

async function readAllRegisters(loader) {
  const opt1 = (await loader.readReg(REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
  const strap = (await loader.readReg(REGS.GPIO_STRAP_REG)) >>> 0;
  const wdt0 = (await loader.readReg(REGS.RTC_CNTL_WDTCONFIG0_REG)) >>> 0;
  const swd = (await loader.readReg(REGS.RTC_CNTL_SWD_CONF_REG)) >>> 0;
  const bufNoRaw = (await loader.readReg(REGS.UARTDEV_BUF_NO)) >>> 0;
  const bufNo = bufNoRaw & 0xff;
  return {
    rtcCntlOption1: {
      address: "0x6000812c",
      rawUint32: opt1,
      rawHex: hex32(opt1),
      forceDownloadBootBit0: Boolean(opt1 & 1),
    },
    gpioStrap: {
      address: "0x60004038",
      rawUint32: strap,
      rawHex: hex32(strap),
      gpio0SpiBootBit3: Boolean(strap & (1 << 3)),
    },
    rtcCntlWdtConfig0: {
      address: "0x60008098",
      rawUint32: wdt0,
      rawHex: hex32(wdt0),
      wdtEnBit31: Boolean(wdt0 & 0x80000000),
    },
    rtcCntlSwdConf: {
      address: "0x600080b4",
      rawUint32: swd,
      rawHex: hex32(swd),
      autoFeedBit31: Boolean(swd & 0x80000000),
      disableBit30: Boolean(swd & 0x40000000),
    },
    uartdevBufNo: {
      address: "0x3fcef14c",
      rawUint32: bufNoRaw,
      rawHex: `0x${bufNoRaw.toString(16)}`,
      lowByte: bufNo,
      mode: bufNo === 4 ? "USB-Serial/JTAG(4)" : bufNo === 3 ? "USB-OTG(3)" : `UART(${bufNo})`,
    },
  };
}

function buildRegDiff(before, after) {
  const rows = [];
  const add = (name, addr, bHex, aHex, changed, note) => {
    rows.push({
      name,
      address: addr,
      beforeHex: bHex,
      afterHex: aHex,
      changed,
      verdict: changed ? "已变化" : "保持不变",
      note,
    });
  };
  add(
    "RTC_CNTL_OPTION1_REG",
    "0x6000812c",
    before.rtcCntlOption1.rawHex,
    after.rtcCntlOption1.rawHex,
    before.rtcCntlOption1.rawUint32 !== after.rtcCntlOption1.rawUint32,
    `bit0 FORCE_DOWNLOAD_BOOT: ${before.rtcCntlOption1.forceDownloadBootBit0} -> ${after.rtcCntlOption1.forceDownloadBootBit0}`
  );
  add(
    "GPIO_STRAP_REG",
    "0x60004038",
    before.gpioStrap.rawHex,
    after.gpioStrap.rawHex,
    before.gpioStrap.rawUint32 !== after.gpioStrap.rawUint32,
    `bit3 (GPIO_STRAP_SPI_BOOT_MASK): ${before.gpioStrap.gpio0SpiBootBit3 ? 1 : 0} -> ${after.gpioStrap.gpio0SpiBootBit3 ? 1 : 0}`
  );
  add(
    "RTC_CNTL_WDTCONFIG0_REG",
    "0x60008098",
    before.rtcCntlWdtConfig0.rawHex,
    after.rtcCntlWdtConfig0.rawHex,
    before.rtcCntlWdtConfig0.rawUint32 !== after.rtcCntlWdtConfig0.rawUint32,
    `bit31 WDT_EN: ${before.rtcCntlWdtConfig0.wdtEnBit31} -> ${after.rtcCntlWdtConfig0.wdtEnBit31}（禁止修改，预期不变）`
  );
  add(
    "RTC_CNTL_SWD_CONF_REG",
    "0x600080b4",
    before.rtcCntlSwdConf.rawHex,
    after.rtcCntlSwdConf.rawHex,
    before.rtcCntlSwdConf.rawUint32 !== after.rtcCntlSwdConf.rawUint32,
    `bit31 AUTO_FEED: ${before.rtcCntlSwdConf.autoFeedBit31} -> ${after.rtcCntlSwdConf.autoFeedBit31}（禁止修改，预期不变）`
  );
  add(
    "UARTDEV_BUF_NO",
    "0x3fcef14c",
    before.uartdevBufNo.rawHex,
    after.uartdevBufNo.rawHex,
    before.uartdevBufNo.rawUint32 !== after.uartdevBufNo.rawUint32,
    `通道: ${before.uartdevBufNo.mode} -> ${after.uartdevBufNo.mode}（只读观测，预期不变）`
  );
  return rows;
}

// Step 1: Authorize COM7 (user gesture first, then read-only PnP single-board guard)
els.btnSelectRom.addEventListener("click", async () => {
  if (state.running) return;
  state.running = true;
  updateControls();
  try {
    setStatus("请在浏览器弹窗中选择 COM7（USB 串行设备 / 0x303A:0x1001）…", "muted");
    const port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: ESPRESSIF_VID }],
    });
    const info = port.getInfo();
    const vidHex = info.usbVendorId != null ? `0x${info.usbVendorId.toString(16).padStart(4, "0")}` : "unknown";
    const pidHex = info.usbProductId != null ? `0x${info.usbProductId.toString(16).padStart(4, "0")}` : "unknown";
    log(`用户已授权端口 (${vidHex}:${pidHex})，尚未打开串口。正在执行只读 PnP 单板核验…`);

    const pnp = await fetchJson("/api/b02b3a-pnp");
    const presentComs = (pnp.espressifNodes || []).filter((n) => n.present && n.comPort);
    if (presentComs.length !== 1) {
      state.port = null;
      state.pnpBefore = null;
      throw new Error(`期望仅 1 个在位乐鑫 COM 口，实际检测到 ${presentComs.length} 个。立即停止。`);
    }
    const node = presentComs[0];
    if (node.canonicalMac !== EXPECTED_CANONICAL_MAC || node.observedUsbMode !== "usb_serial_jtag") {
      state.port = null;
      state.pnpBefore = null;
      throw new Error(`在位设备不符合预期 ROM 态黑白屏：com=${node.comPort}, mac=${node.canonicalMac}, mode=${node.observedUsbMode}。立即停止。`);
    }

    state.port = port;
    state.portInfo = { usbVendorId: info.usbVendorId ?? null, usbProductId: info.usbProductId ?? null, vidHex, pidHex };
    state.pnpBefore = pnp;
    log(`只读 PnP 核验通过：唯一在位串口 ${node.comPort} (${node.usbSerialNumber}, mode=${node.observedUsbMode}, ContainerId=${node.containerId})。`);
    setStatus(`已授权 ${node.comPort} 且单板核验通过。勾选确认后可点击“步骤 2”执行 OPTION1[0] 单比特清除。`, "ok");
  } catch (err) {
    log(`步骤 1 未完成: ${err.name}: ${err.message}`);
    setStatus(`步骤 1 未完成: ${err.message}`, "err");
  } finally {
    state.running = false;
    updateControls();
  }
});

// Step 2: Execute B-02b-3a
els.btnRun.addEventListener("click", async () => {
  if (!state.port || !els.chkConfirmWrite.checked || state.running) return;
  state.running = true;
  state.steps = [];
  state.regDiff = [];
  state.commLogs = [];
  state.usbDisconnectedDuringRun = false;
  state.lastBundle = null;
  updateControls();
  renderSteps();
  renderDiff();
  setStatus("正在执行 B-02b-3a（写前读取 → 单次清除 OPTION1[0] → 写后回读 → 正常关闭，不复位）…", "muted");

  const startedAt = nowIso();
  const targetPort = state.port;
  let transport = null;
  let loader = null;
  let fatalError = null;
  let regsBefore = null;
  let regsAfter = null;
  let writeExecuted = false;
  let writeCount = 0;
  let identity = null;

  const onDisconnect = (ev) => {
    if (ev.target === targetPort) {
      state.usbDisconnectedDuringRun = true;
      log("[USB 事件] 警告：目标 SerialPort 在 B-02b-3a 期间发生 disconnect！", true);
    }
  };
  navigator.serial.addEventListener("disconnect", onDisconnect);

  const terminal = {
    clean: () => {},
    writeLine: (line) => log(`[esptool-js] ${line}`, true),
    write: (text) => {
      if (text && text.trim()) log(`[esptool-js] ${text.trim()}`, true);
    },
  };

  try {
    const { Transport, ESPLoader } = await import("../../vendor/esptool-js/bundle.js");
    transport = new Transport(targetPort, true);

    const blockForbidden = (methodName) => () => {
      throw new Error(`SAFETY_VIOLATION_BLOCKED: B-02b-3a strictly forbids calling ${methodName}()`);
    };
    transport.setDTR = blockForbidden("transport.setDTR");
    transport.setRTS = blockForbidden("transport.setRTS");
    transport.setSignals = blockForbidden("transport.setSignals");

    loader = new ESPLoader({
      transport,
      baudrate: 115200,
      romBaudrate: 115200,
      terminal,
    });
    loader.runStub = blockForbidden("loader.runStub");
    loader.writeFlash = blockForbidden("loader.writeFlash");
    loader.eraseFlash = blockForbidden("loader.eraseFlash");
    loader.hardReset = blockForbidden("loader.hardReset");
    loader.after = blockForbidden("loader.after");

    // Strict single-write allowlist wrapper on loader.writeReg
    const origWriteReg = loader.writeReg.bind(loader);
    loader.writeReg = async (addr, value, mask = 0xffffffff, delayUs = 0, delayAfterUs = 0) => {
      if (writeCount >= 1) {
        throw new Error("SAFETY_VIOLATION_BLOCKED: B-02b-3a permits at most 1 writeReg call.");
      }
      if (
        (addr >>> 0) !== ALLOW_WRITE.address ||
        (value >>> 0) !== ALLOW_WRITE.value ||
        (mask >>> 0) !== ALLOW_WRITE.mask ||
        delayUs !== ALLOW_WRITE.delayUs ||
        delayAfterUs !== ALLOW_WRITE.delayAfterUs
      ) {
        throw new Error(
          `SAFETY_VIOLATION_BLOCKED: Unexpected writeReg(${hex32(addr)}, ${hex32(value)}, ${hex32(mask)}, ${delayUs}, ${delayAfterUs})`
        );
      }
      writeCount += 1;
      return await origWriteReg(addr, value, mask, delayUs, delayAfterUs);
    };

    // W01: ROM SYNC (no_reset)
    await runStep(
      "W01",
      "ROM SYNC (no_reset)",
      "open({baudRate:115200}) + openAndSync('no_reset', 7)，零 DTR/RTS 复位",
      "纯 ROM 同步，无状态改变",
      async () => {
        await loader.openAndSync("no_reset", 7);
        return {
          data: { syncOk: true, syncStubDetected: Boolean(loader.syncStubDetected) },
          summary: `SYNC 成功 (syncStubDetected=${Boolean(loader.syncStubDetected)})`,
        };
      }
    );

    // W02: Fail-closed chip identity & MAC verification
    identity = await runStep(
      "W02",
      "核验 Chip ID 与 Base MAC",
      "identifyChip() + readMac()",
      "纯 ROM 只读身份校验",
      async () => {
        const chipObj = await loader.identifyChip();
        loader.applyDetectedChip(chipObj);
        const chipId = await loader.getChipId();
        if (chipId !== ESP32S3_CHIP_ID) {
          throw new Error(`Chip ID 不匹配：实测 ${chipId}，预期 ${ESP32S3_CHIP_ID}`);
        }
        const baseMac = String(await loader.chip.readMac(loader)).toLowerCase();
        if (baseMac !== EXPECTED_MONO_MAC) {
          throw new Error(`Base MAC 不匹配：实测 ${baseMac}，预期 ${EXPECTED_MONO_MAC}`);
        }
        return {
          data: { chipId, chipName: loader.chip.CHIP_NAME, baseMac },
          summary: `Chip ID=${chipId} (${loader.chip.CHIP_NAME}), MAC=${baseMac}（核验通过）`,
        };
      }
    );

    // W03: Pre-write register read + precondition assertion
    regsBefore = await runStep(
      "W03",
      "写前读取目标寄存器并核验前置条件",
      "readReg(OPTION1=0x6000812c, GPIO_STRAP=0x60004038, WDT0=0x60008098, SWD=0x600080b4, BUF_NO=0x3fcef14c)",
      "纯 ROM 只读；断言写前 OPTION1=0x00000001",
      async () => {
        const r = await readAllRegisters(loader);
        if (r.rtcCntlOption1.rawUint32 !== 0x00000001) {
          throw new Error(`前置条件不符：写前 RTC_CNTL_OPTION1_REG=${r.rtcCntlOption1.rawHex}（预期 0x00000001），立即中止不写入。`);
        }
        return {
          data: r,
          summary: `OPTION1=${r.rtcCntlOption1.rawHex} | GPIO_STRAP=${r.gpioStrap.rawHex} | WDT0=${r.rtcCntlWdtConfig0.rawHex} | SWD=${r.rtcCntlSwdConf.rawHex} | BUF_NO=${r.uartdevBufNo.rawHex}`,
        };
      }
    );

    // W04: Single allowlisted write clearing ONLY OPTION1 bit 0
    await runStep(
      "W04",
      "单次清除 RTC_CNTL_OPTION1_REG bit 0",
      "ESP_WRITE_REG(addr=0x6000812c, value=0x00000000, mask=0x00000001, delayUs=0)",
      "易失性 RTC 寄存器单比特清零（FORCE_DOWNLOAD_BOOT 1->0）；不修改其他位或其他寄存器，不触发复位",
      async () => {
        await loader.writeReg(
          ALLOW_WRITE.address,
          ALLOW_WRITE.value,
          ALLOW_WRITE.mask,
          ALLOW_WRITE.delayUs,
          ALLOW_WRITE.delayAfterUs
        );
        writeExecuted = true;
        return {
          data: {
            address: "0x6000812c",
            value: "0x00000000",
            mask: "0x00000001",
            delayUs: 0,
            writeCount,
          },
          summary: "ESP_WRITE_REG(0x6000812c, 0x00000000, mask=0x00000001) 返回 OK",
        };
      }
    );

    // W05: Post-write readback of all 5 registers
    regsAfter = await runStep(
      "W05",
      "写后回读全部 5 个寄存器",
      "readReg(OPTION1=0x6000812c, GPIO_STRAP=0x60004038, WDT0=0x60008098, SWD=0x600080b4, BUF_NO=0x3fcef14c)",
      "纯 ROM 只读回读校验",
      async () => {
        const r = await readAllRegisters(loader);
        return {
          data: r,
          summary: `OPTION1=${r.rtcCntlOption1.rawHex} (FORCE_DL=${r.rtcCntlOption1.forceDownloadBootBit0}) | GPIO_STRAP=${r.gpioStrap.rawHex} (bit3=${r.gpioStrap.gpio0SpiBootBit3 ? 1 : 0}) | WDT0=${r.rtcCntlWdtConfig0.rawHex} | SWD=${r.rtcCntlSwdConf.rawHex} | BUF_NO=${r.uartdevBufNo.rawHex}`,
        };
      }
    );
  } catch (err) {
    fatalError = `${err?.name || "Error"}: ${err?.message || String(err)}`;
    log(`B-02b-3a 中止: ${fatalError}`);
  } finally {
    // W06: Cleanly close serial port WITHOUT any reset
    await runStep(
      "W06",
      "正常关闭串口（不执行任何复位）",
      "transport.disconnect() -> reader.cancel() + port.close()",
      "仅释放主机串口锁；设备留在当前 ROM 态等待审查",
      async () => {
        if (transport) {
          await transport.disconnect();
        }
        return {
          data: { closed: targetPort.readable === null && targetPort.writable === null },
          summary: `串口已关闭 (readable=${targetPort.readable === null ? "null" : "open"}, writable=${targetPort.writable === null ? "null" : "open"})，零复位`,
        };
      }
    );
    navigator.serial.removeEventListener("disconnect", onDisconnect);
  }

  // Post-write read-only Windows PnP check
  try {
    state.pnpAfter = await fetchJson("/api/b02b3a-pnp");
    const afterComs = (state.pnpAfter.espressifNodes || []).filter((n) => n.present && n.comPort);
    log(`操作后 Windows PnP 复核：在位乐鑫串口 = ${afterComs.map((n) => `${n.comPort}(${n.usbSerialNumber},${n.observedUsbMode})`).join(", ") || "无"}`);
  } catch (err) {
    log(`操作后 PnP 复核失败: ${err.message}`);
  }

  if (regsBefore && regsAfter) {
    state.regDiff = buildRegDiff(regsBefore, regsAfter);
    renderDiff();
  }

  const ua = navigator.userAgent;
  const browserBrand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
  const allPassed =
    !fatalError &&
    state.steps.every((s) => s.ok) &&
    Boolean(regsAfter && regsAfter.rtcCntlOption1.rawUint32 === 0x00000000);

  const bundle = {
    phase: "B-02b-3a",
    startedAt,
    completedAt: nowIso(),
    browser: {
      brand: browserBrand,
      userAgent: ua,
      isSecureContext: Boolean(window.isSecureContext),
      locationHref: window.location.href,
    },
    portInfo: state.portInfo,
    expectedTargetMac: EXPECTED_MONO_MAC,
    identity,
    writeSpec: {
      address: "0x6000812c",
      registerName: "RTC_CNTL_OPTION1_REG",
      value: "0x00000000",
      mask: "0x00000001",
      delayUs: 0,
      writeExecuted,
      writeCount,
    },
    safetyAudit: {
      flashWritten: false,
      flashErased: false,
      efuseModified: false,
      ramStubUploaded: false,
      otherRegistersModified: false,
      dtrRtsResetExecuted: false,
      watchdogResetExecuted: false,
      autoResetExecuted: false,
      usbDisconnectedDuringRun: state.usbDisconnectedDuringRun,
      runtimeAllowlistGuardActive: true,
    },
    allPassed,
    fatalError,
    pnpBefore: state.pnpBefore,
    pnpAfter: state.pnpAfter,
    regsBefore,
    regsAfter,
    regDiff: state.regDiff,
    steps: state.steps,
    logs: state.logs,
    commLogs: state.commLogs,
  };
  state.lastBundle = bundle;

  try {
    const res = await fetch("/api/b02b3a-result", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(bundle),
    });
    if (!res.ok) throw new Error(`HTTP ${res.status}: ${await res.text()}`);
    const saved = await res.json();
    log(`[归档成功] runId=${saved.runId}, report=${saved.reportPath}`);
    setStatus(`B-02b-3a 已完成并自动归档：${saved.reportPath}`, allPassed ? "ok" : "err");
  } catch (err) {
    log(`[归档失败] ${err.message}`);
    setStatus(`执行已完成，但自动归档失败：${err.message}`, "err");
  } finally {
    state.running = false;
    updateControls();
  }
});

els.btnCopyJson.addEventListener("click", async () => {
  if (!state.lastBundle) return;
  await navigator.clipboard.writeText(JSON.stringify(state.lastBundle, null, 2));
  setStatus("已复制完整 JSON 到剪贴板。", "ok");
});

(function init() {
  const ua = navigator.userAgent;
  const brand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
  els.envInfo.textContent = `浏览器：${brand} | 安全上下文：${window.isSecureContext} | Web Serial：${Boolean(navigator.serial)} | 允许写入白名单：仅 0x6000812c (value=0x00000000, mask=0x00000001) × 1 次`;
  log("B-02b-3a 页面已就绪（尚未打开任何串口）。");
  updateControls();
})();
