/**
 * Phase B-02a Strictly Read-Only ESP32-S3 ROM Inspection Runner.
 *
 * STRICT SAFETY INVARIANTS:
 * - ZERO writeFlash / eraseFlash / eFuse writes.
 * - ZERO 1200 bps touch, ZERO DTR/RTS reset sequences, ZERO after("hard_reset").
 * - ZERO watchdog register writes (RTC_CNTL_WDTCONFIG0 / RTC_CNTL_SWD_CONF are READ-ONLY here).
 * - Fixed 115200 baud (no unnecessary Web Serial close/reopen).
 * - Fail-closed MAC verification against target monochrome board 44:b1:76:a3:2c:08.
 */

import {
  APP_OFFSET,
  ESP32S3_CHIP_ID,
  EXPECTED_PARTITION_SHA256,
  PARTITION_OFFSET,
  PARTITION_SIZE,
  sha256Hex,
  validatePartitionTable,
} from "../../js/firmware.js";

const EXPECTED_MONO_MAC = "44:b1:76:a3:2c:08";
const ESPRESSIF_VID = 0x303a;

// Read-only ESP32-S3 registers (verified against ESP-IDF v5.4.1 headers)
const RO_REGS = Object.freeze({
  GPIO_STRAP_REG: 0x60004038,
  UARTDEV_BUF_NO: 0x3fcef14c,
  RTC_CNTL_OPTION1_REG: 0x6000812c,
  RTC_CNTL_WDTCONFIG0_REG: 0x60008098,
  RTC_CNTL_SWD_CONF_REG: 0x600080b4,
});

const els = {
  envInfo: document.getElementById("env-info"),
  chkRomConfirmed: document.getElementById("chk-rom-confirmed"),
  chkStubAware: document.getElementById("chk-stub-aware"),
  btnSelectPort: document.getElementById("btn-select-port"),
  btnRun: document.getElementById("btn-run-b02a"),
  btnSaveServer: document.getElementById("btn-save-server"),
  btnCopyJson: document.getElementById("btn-copy-json"),
  statusLine: document.getElementById("status-line"),
  stepsTbody: document.getElementById("steps-tbody"),
  logOut: document.getElementById("log-out"),
};

const state = {
  port: null,
  portInfo: null,
  running: false,
  usbDisconnectedDuringRun: false,
  logs: [],
  commLogs: [],
  lastBundle: null,
  steps: [],
};

function nowIso() {
  return new Date().toISOString();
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
  els.statusLine.className = cls;
}

function updateControls() {
  const hasSerial = Boolean(window.isSecureContext && navigator.serial && window.crypto && window.crypto.subtle);
  const prereqOk = els.chkRomConfirmed.checked && els.chkStubAware.checked;
  els.btnSelectPort.disabled = !hasSerial || !prereqOk || state.running;
  els.btnRun.disabled = !hasSerial || !prereqOk || !state.port || state.running;
  els.btnSaveServer.disabled = !state.lastBundle || state.running;
  els.btnCopyJson.disabled = !state.lastBundle;
}

function renderSteps() {
  els.stepsTbody.textContent = "";
  if (!state.steps.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 7;
    td.className = "muted";
    td.textContent = "尚未开始执行";
    tr.appendChild(td);
    els.stepsTbody.appendChild(tr);
    return;
  }
  for (const s of state.steps) {
    const tr = document.createElement("tr");
    const cells = [
      `${s.stepId}: ${s.name}`,
      s.status === "PASS" ? "通过" : s.status === "RUNNING" ? "执行中…" : `失败 (${s.error || ""})`,
      s.durationMs != null ? `${s.durationMs} ms` : "—",
      `重试=${s.retried ? "是" : "否"} / 断线=${s.usbDisconnected ? "是" : "否"}`,
      s.usesRamStub ? "是" : "否",
      `请求: ${s.requestSummary} | 返回: ${s.responseSummary || "—"}`,
      s.sideEffect,
    ];
    cells.forEach((text, idx) => {
      const td = document.createElement("td");
      td.textContent = text;
      if (idx === 1) {
        td.className = s.status === "PASS" ? "ok" : s.status === "FAIL" ? "err" : "muted";
      }
      tr.appendChild(td);
    });
    els.stepsTbody.appendChild(tr);
  }
}

function parseAppHeader(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < 288) {
    return { valid: false, reason: "read length < 288" };
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const imageMagic = bytes[0];
  const segmentCount = bytes[1];
  const spiMode = bytes[2];
  const spiSpeedSize = bytes[3];
  const entryAddr = view.getUint32(4, true);
  const chipId = view.getUint16(12, true);
  const hashAppended = bytes[23];
  const appDescMagic = view.getUint32(32, true);
  const readStr = (off, len) => {
    let end = off;
    while (end < off + len && end < bytes.length && bytes[end] !== 0) end++;
    return new TextDecoder().decode(bytes.subarray(off, end));
  };
  return {
    validImageMagic: imageMagic === 0xe9,
    imageMagicHex: `0x${imageMagic.toString(16)}`,
    segmentCount,
    spiMode,
    spiSpeedSizeHex: `0x${spiSpeedSize.toString(16)}`,
    entryAddrHex: `0x${entryAddr.toString(16)}`,
    chipId,
    hashAppended: hashAppended === 1,
    validAppDescMagic: appDescMagic === 0xabcd5432,
    appDescMagicHex: `0x${appDescMagic.toString(16)}`,
    secureVersion: view.getUint32(36, true),
    version: readStr(48, 32),
    projectName: readStr(80, 32),
    compileTime: readStr(112, 16),
    compileDate: readStr(128, 16),
    idfVer: readStr(144, 32),
  };
}

async function runStep(stepId, name, requestSummary, { usesRamStub, sideEffect }, fn) {
  const step = {
    stepId,
    name,
    requestSummary,
    responseSummary: "",
    responseData: null,
    durationMs: null,
    ok: false,
    status: "RUNNING",
    retried: false,
    usbDisconnected: false,
    usesRamStub: Boolean(usesRamStub),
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
    step.error = `${err && err.name ? err.name : "Error"}: ${err && err.message ? err.message : String(err)}`;
    log(`!!! [${stepId}] FAIL (${step.durationMs} ms): ${step.error}`);
    renderSteps();
    throw err;
  }
}

async function postToLocalServer(bundle) {
  try {
    const res = await fetch("/api/b02a-result", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(bundle),
    });
    if (!res.ok) {
      const txt = await res.text();
      throw new Error(`HTTP ${res.status}: ${txt}`);
    }
    const saved = await res.json();
    log(`已自动归档至本地研究目录: ${JSON.stringify(saved)}`);
    setStatus(`实验结束并已归档：${saved.reportPath}`, bundle.allRequiredPassed ? "ok" : "err");
    return saved;
  } catch (err) {
    log(`自动 POST /api/b02a-result 失败（可使用“复制完整 JSON”手工保存）: ${err.message}`);
    setStatus("实验已结束，但本地归档服务未响应，请点击“复制完整 JSON”。", "err");
    return null;
  }
}

async function executeB02a() {
  if (!state.port || state.running) return;
  state.running = true;
  state.steps = [];
  state.commLogs = [];
  state.usbDisconnectedDuringRun = false;
  state.lastBundle = null;
  updateControls();
  renderSteps();
  setStatus("正在执行 B-02a 只读体检（固定 115200，no_reset，零 Flash/WDT 写入）…", "muted");

  const startedAt = nowIso();
  const targetPort = state.port;
  let transport = null;
  let loader = null;
  let fatalError = null;

  const onDisconnect = (ev) => {
    if (ev.target === targetPort) {
      state.usbDisconnectedDuringRun = true;
      log("[USB 事件] 目标 SerialPort 发生 disconnect！", true);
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
    transport = new Transport(targetPort, true); // enable tracing for comm log
    loader = new ESPLoader({
      transport,
      baudrate: 115200,
      romBaudrate: 115200,
      terminal,
    });

    // Step 1: ROM SYNC (no_reset, zero DTR/RTS)
    await runStep(
      "S01",
      "ROM SYNC (no_reset)",
      "open({baudRate:115200}) + openAndSync('no_reset', 7), 零 DTR/RTS 复位",
      { usesRamStub: false, sideEffect: "无芯片持久状态变化；打开串口并发送 SLIP ESP_SYNC" },
      async () => {
        await loader.openAndSync("no_reset", 7);
        const stubAlready = Boolean(loader.syncStubDetected);
        return {
          data: { syncOk: true, syncStubDetected: stubAlready, romBaudrate: 115200 },
          summary: `SYNC 成功 (syncStubDetected=${stubAlready})`,
        };
      }
    );

    // Step 2: Chip ID & chip identification
    const chipIdInfo = await runStep(
      "S02",
      "读取 Chip ID",
      "identifyChip() -> GET_SECURITY_INFO (0x14)",
      { usesRamStub: false, sideEffect: "纯 ROM 只读" },
      async () => {
        const chipObj = await loader.identifyChip();
        loader.applyDetectedChip(chipObj);
        const chipId = await loader.getChipId();
        if (chipId !== ESP32S3_CHIP_ID) {
          throw new Error(`目标芯片 ID 不匹配：实际 ${chipId}，预期 ESP32-S3 (${ESP32S3_CHIP_ID})`);
        }
        return {
          data: { chipId, chipName: loader.chip.CHIP_NAME, secureDownloadMode: Boolean(loader.secureDownloadMode) },
          summary: `Chip ID=${chipId} (${loader.chip.CHIP_NAME}), SDM=${Boolean(loader.secureDownloadMode)}`,
        };
      }
    );

    // Step 3: Base MAC + fail-closed identity check against monochrome target
    await runStep(
      "S03",
      "读取 Base MAC 并核验目标黑白屏",
      "readMac() -> ESP_READ_REG(0x60007044, 0x60007048)",
      { usesRamStub: false, sideEffect: "纯 ROM 只读" },
      async () => {
        const mac = String(await loader.chip.readMac(loader)).toLowerCase();
        const matchesTarget = mac === EXPECTED_MONO_MAC;
        if (!matchesTarget) {
          throw new Error(`Base MAC 不匹配目标黑白屏！实测=${mac}，预期=${EXPECTED_MONO_MAC}，立即中止。`);
        }
        return {
          data: { baseMac: mac, expectedMonoMac: EXPECTED_MONO_MAC, matchesTarget },
          summary: `MAC=${mac}（与黑白屏目标完全一致）`,
        };
      }
    );

    // Step 4: Chip Revision & Features
    await runStep(
      "S04",
      "读取 Chip Revision 与特性",
      "getChipDescription() + getChipFeatures() + getCrystalFreq() (eFuse Block1/2 只读)",
      { usesRamStub: false, sideEffect: "纯 ROM 只读" },
      async () => {
        const description = await loader.chip.getChipDescription(loader);
        const majorRev = await loader.chip.getMajorChipVersion(loader);
        const minorRev = await loader.chip.getMinorChipVersion(loader);
        const features = await loader.chip.getChipFeatures(loader);
        const crystalMHz = await loader.chip.getCrystalFreq(loader);
        return {
          data: { description, majorRev, minorRev, features, crystalMHz },
          summary: `${description} | ${features.join(", ")} | XTAL ${crystalMHz} MHz`,
        };
      }
    );

    // Step 5: Security Info
    await runStep(
      "S05",
      "读取 Security Info",
      "getSecurityInfo(false) -> GET_SECURITY_INFO (0x14)",
      { usesRamStub: false, sideEffect: "纯 ROM 只读" },
      async () => {
        const sec = await loader.getSecurityInfo(false);
        return {
          data: sec,
          summary: `flags=0x${sec.flags.toString(16)}, flashCryptCnt=${sec.flashCryptCnt}, chipId=${sec.chipId}, apiVer=${sec.apiVersion}, SDM=${Boolean(sec.parsedFlags?.SECURE_DOWNLOAD_ENABLE)}`,
        };
      }
    );

    // Step 6: GPIO_STRAP read-only (BEFORE stub)
    await runStep(
      "S06",
      "读取 GPIO_STRAP 状态",
      `readReg(0x${RO_REGS.GPIO_STRAP_REG.toString(16)})`,
      { usesRamStub: false, sideEffect: "纯 ROM 只读" },
      async () => {
        const val = (await loader.readReg(RO_REGS.GPIO_STRAP_REG)) >>> 0;
        const gpio0SpiBoot = Boolean(val & (1 << 3));
        return {
          data: {
            address: "0x60004038",
            rawHex: `0x${val.toString(16).padStart(8, "0")}`,
            rawUint32: val,
            gpio0SpiBootBit3: gpio0SpiBoot,
          },
          summary: `GPIO_STRAP=0x${val.toString(16).padStart(8, "0")} (bit3 GPIO0=${gpio0SpiBoot ? "1/SPI_BOOT" : "0/DOWNLOAD_BOOT"})`,
        };
      }
    );

    // Step 7: Other read-only registers (UARTDEV_BUF_NO, OPTION1, WDTCONFIG0, SWD_CONF — ZERO WRITE!)
    await runStep(
      "S07",
      "读取只读状态寄存器（含 WDT/OPTION1 只读观测）",
      "readReg(UARTDEV_BUF_NO=0x3fcef14c, OPTION1=0x6000812c, WDTCONFIG0=0x60008098, SWD_CONF=0x600080b4)",
      { usesRamStub: false, sideEffect: "纯 ROM 只读（未修改任何看门狗或 RTC 寄存器）" },
      async () => {
        const bufNoRaw = (await loader.readReg(RO_REGS.UARTDEV_BUF_NO)) >>> 0;
        const bufNo = bufNoRaw & 0xff;
        const opt1 = (await loader.readReg(RO_REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
        const wdt0 = (await loader.readReg(RO_REGS.RTC_CNTL_WDTCONFIG0_REG)) >>> 0;
        const swd = (await loader.readReg(RO_REGS.RTC_CNTL_SWD_CONF_REG)) >>> 0;
        // Verified against ESP-IDF v5.4.1 esp_rom/esp32s3/esp_rom_caps.h & B-02a real hardware:
        // ESP_ROM_USB_OTG_NUM = 3, ESP_ROM_USB_SERIAL_DEVICE_NUM = 4
        const usbModeLabel = bufNo === 4 ? "USB-Serial/JTAG(4)" : bufNo === 3 ? "USB-OTG(3)" : `UART(${bufNo})`;
        const data = {
          uartdevBufNo: { address: "0x3fcef14c", rawHex: `0x${bufNoRaw.toString(16)}`, lowByte: bufNo, mode: usbModeLabel },
          rtcCntlOption1: { address: "0x6000812c", rawHex: `0x${opt1.toString(16).padStart(8, "0")}`, forceDownloadBootBit0: Boolean(opt1 & 1) },
          rtcCntlWdtConfig0: { address: "0x60008098", rawHex: `0x${wdt0.toString(16).padStart(8, "0")}`, wdtEnBit31: Boolean(wdt0 & 0x80000000) },
          rtcCntlSwdConf: { address: "0x600080b4", rawHex: `0x${swd.toString(16).padStart(8, "0")}`, autoFeedBit31: Boolean(swd & 0x80000000), disableBit30: Boolean(swd & 0x40000000) },
        };
        return {
          data,
          summary: `BUF_NO=${usbModeLabel} | OPTION1_FORCE_DL=${Boolean(opt1 & 1)} | WDT_EN=${Boolean(wdt0 & 0x80000000)} | SWD_AUTO_FEED=${Boolean(swd & 0x80000000)}`,
        };
      }
    );

    if (chipIdInfo.secureDownloadMode) {
      throw new Error("设备处于 Secure Download Mode，无法上传 RAM stub 或读取 Flash，停止后续步骤。");
    }

    // Step 8: Upload volatile RAM stub (required by esptool-js for readFlash)
    await runStep(
      "S08",
      "上传易失性 RAM Stub",
      "runStub() -> ESP_MEM_BEGIN/DATA/END (写入片内 IRAM/DRAM，不换波特率)",
      { usesRamStub: true, sideEffect: "改变片内易失 RAM 执行状态（stub 接管 ROM 通信）；不修改 Flash/NVS/eFuse/WDT，复位即清除" },
      async () => {
        await loader.runStub();
        return {
          data: { isStubRunning: Boolean(loader.IS_STUB), baudrateKept: loader.baudrate },
          summary: `Stub 运行中=${Boolean(loader.IS_STUB)}，保持 ${loader.baudrate} bps（无串口重开）`,
        };
      }
    );

    // Step 9: Flash ID & Size (SPI1 controller volatile registers RDID 0x9F)
    await runStep(
      "S09",
      "读取 Flash ID 与容量",
      "readFlashId() (SPI JEDEC RDID 0x9F) + detectFlashSize()",
      { usesRamStub: true, sideEffect: "经 SPI1 易失控制器寄存器 (0x60002000+) 发起只读 RDID 0x9F 并恢复原寄存器；零 Flash 写/擦" },
      async () => {
        const flashId = (await loader.readFlashId()) >>> 0;
        const flashSize = await loader.detectFlashSize();
        const manufacturerHex = `0x${(flashId & 0xff).toString(16).padStart(2, "0")}`;
        const deviceIdHex = `0x${((flashId >> 8) & 0xffff).toString(16).padStart(4, "0")}`;
        return {
          data: { flashIdHex: `0x${flashId.toString(16).padStart(6, "0")}`, manufacturerHex, deviceIdHex, flashSize },
          summary: `Flash ID=0x${flashId.toString(16).padStart(6, "0")} (mfg=${manufacturerHex}), 容量=${flashSize}`,
        };
      }
    );

    // Step 10: Read 0x8000 partition table (3072 B)
    await runStep(
      "S10",
      "读取 0x8000 分区表摘要",
      `readFlash(0x${PARTITION_OFFSET.toString(16)}, ${PARTITION_SIZE}) + SHA-256 与结构解析`,
      { usesRamStub: true, sideEffect: "仅通过 RAM stub 执行只读 ESP_READ_FLASH，零 Flash 写/擦" },
      async () => {
        const bytes = await loader.readFlash(PARTITION_OFFSET, PARTITION_SIZE, null);
        const sha256 = await sha256Hex(bytes);
        const check = await validatePartitionTable(bytes);
        return {
          data: {
            offsetHex: `0x${PARTITION_OFFSET.toString(16)}`,
            sizeBytes: bytes.length,
            sha256,
            expectedMonoSha256: EXPECTED_PARTITION_SHA256,
            matchesMonoCanonical: check.ok,
            entries: check.entries || [],
          },
          summary: `${bytes.length} B | SHA-256=${sha256.slice(0, 16)}… | 匹配黑白屏=${check.ok} | 分区=[${(check.entries || []).map((e) => `${e.label}@0x${e.offset.toString(16)}`).join(", ")}]`,
        };
      }
    );

    // Step 11: Read 0x10000 application header (288 B)
    await runStep(
      "S11",
      "读取 0x10000 应用固件头",
      `readFlash(0x${APP_OFFSET.toString(16)}, 288) + 解析 esp_image_header_t 与 esp_app_desc_t`,
      { usesRamStub: true, sideEffect: "仅通过 RAM stub 执行只读 ESP_READ_FLASH，零 Flash 写/擦" },
      async () => {
        const bytes = await loader.readFlash(APP_OFFSET, 288, null);
        const hdrSha256 = await sha256Hex(bytes);
        const parsed = parseAppHeader(bytes);
        return {
          data: {
            offsetHex: `0x${APP_OFFSET.toString(16)}`,
            sizeBytes: bytes.length,
            headerSha256: hdrSha256,
            parsed,
          },
          summary: `magic=${parsed.imageMagicHex}, chipId=${parsed.chipId}, appDesc=${parsed.validAppDescMagic}, ver="${parsed.version}", proj="${parsed.projectName}", build=${parsed.compileDate} ${parsed.compileTime}, idf=${parsed.idfVer}`,
        };
      }
    );
  } catch (err) {
    fatalError = `${err && err.name ? err.name : "Error"}: ${err && err.message ? err.message : String(err)}`;
    log(`B-02a 在步骤执行中中止：${fatalError}`);
  } finally {
    // Step 12: Always close serial port cleanly WITHOUT issuing any reset!
    await runStep(
      "S12",
      "正常停止串口通信并关闭端口（不发复位）",
      "transport.disconnect() -> reader.cancel() + port.close()，零复位命令",
      { usesRamStub: Boolean(loader && loader.IS_STUB), sideEffect: "释放浏览器串口锁并关闭端口；设备仍留在 ROM/stub 态待人工复位恢复" },
      async () => {
        if (transport) {
          await transport.disconnect();
        }
        const readableClosed = targetPort.readable === null;
        const writableClosed = targetPort.writable === null;
        return {
          data: { readableClosed, writableClosed },
          summary: `串口已正常关闭 (readableNull=${readableClosed}, writableNull=${writableClosed})`,
        };
      }
    ).catch(() => {});

    navigator.serial.removeEventListener("disconnect", onDisconnect);

    const passedCount = state.steps.filter((s) => s.ok).length;
    const allRequiredPassed = !fatalError && state.steps.length === 12 && passedCount === 12;

    const bundle = {
      phase: "B-02a",
      startedAt,
      completedAt: nowIso(),
      browser: {
        userAgent: navigator.userAgent,
        isSecureContext: Boolean(window.isSecureContext),
        locationHref: window.location.href,
      },
      portInfo: state.portInfo,
      expectedTargetMac: EXPECTED_MONO_MAC,
      safetyAudit: {
        flashWritten: false,
        flashErased: false,
        efuseModified: false,
        touch1200Executed: false,
        dtrRtsResetExecuted: false,
        watchdogRegistersModified: false,
        ramStubUploaded: state.steps.some((s) => s.stepId === "S08" && s.ok),
        usbDisconnectedDuringRun: state.usbDisconnectedDuringRun,
      },
      allRequiredPassed,
      fatalError,
      steps: state.steps,
      commLogLines: state.commLogs.slice(-300),
      transportTraceTail: transport && transport.traceLog ? transport.traceLog.split("\n").slice(-120) : [],
    };
    state.lastBundle = bundle;
    state.running = false;
    updateControls();

    await postToLocalServer(bundle);
  }
}

// --- Wiring ---
els.envInfo.textContent = `SecureContext=${window.isSecureContext} | WebSerial=${Boolean(navigator.serial)} | WebCrypto=${Boolean(window.crypto?.subtle)} | UA=${navigator.userAgent}`;

els.chkRomConfirmed.addEventListener("change", updateControls);
els.chkStubAware.addEventListener("change", updateControls);

els.btnSelectPort.addEventListener("click", async () => {
  try {
    const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
    state.port = port;
    const info = typeof port.getInfo === "function" ? port.getInfo() || {} : {};
    state.portInfo = {
      usbVendorId: info.usbVendorId ?? null,
      usbProductId: info.usbProductId ?? null,
      vidHex: info.usbVendorId !== undefined ? `0x${info.usbVendorId.toString(16).padStart(4, "0")}` : null,
      pidHex: info.usbProductId !== undefined ? `0x${info.usbProductId.toString(16).padStart(4, "0")}` : null,
    };
    log(`用户已授权 ROM 串口：VID=${state.portInfo.vidHex}, PID=${state.portInfo.pidHex}（尚未打开端口）`);
    setStatus(`已选择串口 (${state.portInfo.vidHex}:${state.portInfo.pidHex})，可点击“2. 开始 B-02a 只读体检”。`, "ok");
    updateControls();
  } catch (err) {
    log(`选择串口取消或失败：${err.name}: ${err.message}`);
    setStatus(`未选择串口：${err.message}`, "err");
  }
});

els.btnRun.addEventListener("click", () => {
  executeB02a();
});

els.btnSaveServer.addEventListener("click", () => {
  if (state.lastBundle) postToLocalServer(state.lastBundle);
});

els.btnCopyJson.addEventListener("click", async () => {
  if (!state.lastBundle) return;
  await navigator.clipboard.writeText(JSON.stringify(state.lastBundle, null, 2));
  log("已复制 B-02a 完整 JSON 到剪贴板。");
});

updateControls();
renderSteps();
