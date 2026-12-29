/**
 * Phase B-02b-1: 1200 bps touch & USB Re-enumeration / Browser Permission Observer.
 *
 * STRICT SAFETY INVARIANTS (B-02b-1 ONLY):
 * - ZERO Flash writes / erases, ZERO eFuse writes.
 * - ZERO register writes (no WDT changes, no RTC_CNTL_OPTION1 clear).
 * - ZERO DTR/RTS reset sequences, ZERO watchdog reset, ZERO ROM exit reset.
 * - ZERO RAM stub upload in B-02b-1 (step 4 is pure ROM SYNC + Chip ID + Base MAC read only).
 * - Never sends any data bytes over serial to the running application.
 */

import { ESP32S3_CHIP_ID } from "../../js/firmware.js";

const EXPECTED_CANONICAL_MAC = "44b176a32c08";
const EXPECTED_COLON_MAC = "44:b1:76:a3:2c:08";
const ESPRESSIF_VID = 0x303a;
const TOUCH_HOLD_MS = 120;

const els = {
  valEnv: document.getElementById("val-env"),
  valLifecycle: document.getElementById("val-lifecycle"),
  valGetPorts: document.getElementById("val-getports"),
  valAppPort: document.getElementById("val-app-port"),
  valRomPort: document.getElementById("val-rom-port"),
  valReauth: document.getElementById("val-reauth"),
  valMacMatch: document.getElementById("val-mac-match"),
  chkIsolated: document.getElementById("chk-isolated"),
  chkAuth1200: document.getElementById("chk-auth-1200"),
  btnSelect: document.getElementById("btn-step1-select"),
  btnTouch: document.getElementById("btn-step2-touch"),
  btnReauth: document.getElementById("btn-step3-reauth"),
  btnSync: document.getElementById("btn-step4-sync"),
  btnArchive: document.getElementById("btn-step5-archive"),
  btnCopy: document.getElementById("btn-copy-json"),
  statusLine: document.getElementById("status-line"),
  stagesTbody: document.getElementById("stages-tbody"),
  logOut: document.getElementById("log-out"),
};

const state = {
  t0: performance.now(),
  startedAt: new Date().toISOString(),
  lifecycle: "IDLE",
  busy: false,
  portTags: new WeakMap(),
  nextPortTag: 1,
  appPort: null,
  appPortInfo: null,
  romPort: null,
  romPortInfo: null,
  romPortSource: null, // "auto_connect_event" | "auto_getPorts" | "manual_requestPort"
  touchExecuted: false,
  browserRequiredReauth: null, // boolean once determined
  disconnectObservedMs: null,
  autoConnectObservedMs: null,
  preTouchPnp: null,
  postTouchPnpSamples: [],
  postSyncPnp: null,
  romSyncResult: null,
  serialEvents: [],
  getPortsSnapshots: [],
  stages: [],
  logs: [],
  lastBundle: null,
};

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function relMs() {
  return Number((performance.now() - state.t0).toFixed(1));
}

function tagPort(port) {
  if (!port) return "null";
  let tag = state.portTags.get(port);
  if (!tag) {
    tag = `P${state.nextPortTag++}`;
    state.portTags.set(port, tag);
  }
  const info = typeof port.getInfo === "function" ? port.getInfo() || {} : {};
  const vid = info.usbVendorId !== undefined ? `0x${info.usbVendorId.toString(16).padStart(4, "0")}` : "none";
  const pid = info.usbProductId !== undefined ? `0x${info.usbProductId.toString(16).padStart(4, "0")}` : "none";
  return `${tag}(${vid}:${pid})`;
}

function portInfoObj(port) {
  const info = typeof port.getInfo === "function" ? port.getInfo() || {} : {};
  return {
    tag: tagPort(port),
    usbVendorId: info.usbVendorId ?? null,
    usbProductId: info.usbProductId ?? null,
    vidHex: info.usbVendorId !== undefined ? `0x${info.usbVendorId.toString(16).padStart(4, "0")}` : null,
    pidHex: info.usbProductId !== undefined ? `0x${info.usbProductId.toString(16).padStart(4, "0")}` : null,
  };
}

function log(msg) {
  const line = `[+${String(relMs()).padStart(8, " ")} ms | ${new Date().toISOString()}] ${msg}`;
  state.logs.push(line);
  els.logOut.textContent = state.logs.join("\n");
  els.logOut.scrollTop = els.logOut.scrollHeight;
}

function setLifecycle(next) {
  state.lifecycle = next;
  els.valLifecycle.textContent = next;
  log(`[LIFECYCLE] -> ${next}`);
}

function setStatus(text, cls = "muted") {
  els.statusLine.textContent = text;
  els.statusLine.className = cls;
}

function recordStage(stageId, name, ok, durationMs, detail) {
  state.stages.push({
    stageId,
    name,
    atRelMs: relMs(),
    timestamp: new Date().toISOString(),
    ok,
    durationMs: durationMs != null ? Number(durationMs.toFixed(1)) : null,
    detail,
  });
  renderStages();
}

function renderStages() {
  els.stagesTbody.textContent = "";
  if (!state.stages.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 5;
    td.className = "muted";
    td.textContent = "尚未开始";
    tr.appendChild(td);
    els.stagesTbody.appendChild(tr);
    return;
  }
  for (const s of state.stages) {
    const tr = document.createElement("tr");
    [
      `${s.stageId}: ${s.name}`,
      `${s.atRelMs} ms`,
      s.durationMs != null ? `${s.durationMs} ms` : "—",
      s.ok ? "成功" : "失败/未自动达成",
      s.detail,
    ].forEach((text, idx) => {
      const td = document.createElement("td");
      td.textContent = text;
      if (idx === 3) td.className = s.ok ? "ok" : "err";
      tr.appendChild(td);
    });
    els.stagesTbody.appendChild(tr);
  }
}

function updateControls() {
  const hasSerial = Boolean(window.isSecureContext && navigator.serial);
  const isolatedOk = els.chkIsolated.checked;
  const auth1200Ok = isolatedOk && els.chkAuth1200.checked;
  els.btnSelect.disabled = !hasSerial || !isolatedOk || state.busy || state.touchExecuted;
  els.btnTouch.disabled = !hasSerial || !auth1200Ok || !state.appPort || state.busy || state.touchExecuted;
  els.btnReauth.disabled = !hasSerial || !state.touchExecuted || state.busy;
  els.btnSync.disabled = !hasSerial || !state.touchExecuted || !state.romPort || state.busy;
  els.btnArchive.disabled = !state.touchExecuted || state.busy;
  els.btnCopy.disabled = !state.lastBundle;

  els.valAppPort.textContent = state.appPort ? tagPort(state.appPort) : "未选择";
  els.valRomPort.textContent = state.romPort
    ? `${tagPort(state.romPort)} (来源=${state.romPortSource}, sameAsApp=${state.romPort === state.appPort})`
    : "尚未获得已授权 ROM 端口";
  els.valReauth.textContent =
    state.browserRequiredReauth === null
      ? "待实测"
      : state.browserRequiredReauth
        ? "需要二次人工授权（getPorts 未自动获权新序列号 ROM 端口）"
        : "免二次授权（浏览器自动识别并放行 ROM 端口）";
}

async function snapshotGetPorts(label) {
  if (!navigator.serial) return [];
  const ports = await navigator.serial.getPorts();
  const snap = {
    label,
    atRelMs: relMs(),
    timestamp: new Date().toISOString(),
    count: ports.length,
    ports: ports.map((p) => ({
      ...portInfoObj(p),
      isAppPortObj: p === state.appPort,
      isRomPortObj: p === state.romPort,
    })),
  };
  state.getPortsSnapshots.push(snap);
  els.valGetPorts.textContent = `${snap.count} [${snap.ports.map((x) => x.tag).join(", ")}]`;
  log(`[getPorts:${label}] count=${snap.count} [${snap.ports.map((x) => x.tag).join(", ")}]`);
  return ports;
}

async function fetchPnpSnapshot(label) {
  try {
    const res = await fetch(`/api/b02b-pnp?label=${encodeURIComponent(label)}`);
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const data = await res.json();
    const present = (data.espressifNodes || []).filter((n) => n.present);
    const summary = present
      .map((n) => `${n.comPort || n.usbInterfaceNumber || "composite"}(${n.usbSerialNumber || "-"},${n.observedUsbMode},${n.containerId || "-"})`)
      .join(" | ");
    log(`[Windows PnP:${label}] present=${present.length}: ${summary || "none"}`);
    return { label, atRelMs: relMs(), ...data };
  } catch (err) {
    log(`[Windows PnP:${label}] 查询失败: ${err.message}`);
    return { label, atRelMs: relMs(), error: err.message };
  }
}

function buildBundle() {
  const ua = navigator.userAgent;
  const browserBrand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
  return {
    phase: "B-02b-1",
    startedAt: state.startedAt,
    completedAt: new Date().toISOString(),
    browser: {
      brand: browserBrand,
      userAgent: ua,
      isSecureContext: Boolean(window.isSecureContext),
      locationHref: window.location.href,
    },
    expectedTarget: {
      board: "Waveshare ESP32-S3-RLCD-4.2 (Monochrome)",
      expectedCanonicalMac: EXPECTED_CANONICAL_MAC,
      expectedColonMac: EXPECTED_COLON_MAC,
    },
    safetyAudit: {
      flashWritten: false,
      flashErased: false,
      efuseModified: false,
      registersWritten: false,
      watchdogModified: false,
      forceDownloadBootCleared: false,
      dtrRtsResetExecuted: false,
      romExitResetExecuted: false,
      ramStubUploaded: false,
      dataBytesSentToRunningApp: 0,
      touch1200Executed: state.touchExecuted,
    },
    appPortInfo: state.appPortInfo,
    romPortInfo: state.romPortInfo,
    romPortSource: state.romPortSource,
    romPortSameObjectAsAppPort: Boolean(state.appPort && state.romPort && state.appPort === state.romPort),
    browserRequiredReauth: state.browserRequiredReauth,
    disconnectObservedMs: state.disconnectObservedMs,
    autoConnectObservedMs: state.autoConnectObservedMs,
    preTouchPnp: state.preTouchPnp,
    postTouchPnpSamples: state.postTouchPnpSamples,
    postSyncPnp: state.postSyncPnp,
    romSyncResult: state.romSyncResult,
    serialEvents: state.serialEvents,
    getPortsSnapshots: state.getPortsSnapshots,
    stages: state.stages,
    logs: state.logs,
  };
}

async function archiveToServer() {
  const bundle = buildBundle();
  state.lastBundle = bundle;
  updateControls();
  try {
    const res = await fetch("/api/b02b-result", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(bundle),
    });
    if (!res.ok) throw new Error(`HTTP ${res.status}: ${await res.text()}`);
    const saved = await res.json();
    log(`[归档成功] runId=${saved.runId}, report=${saved.reportPath}`);
    setStatus(`B-02b-1 数据已自动归档：${saved.reportPath}`, "ok");
    return saved;
  } catch (err) {
    log(`[归档失败] ${err.message}`);
    setStatus(`归档失败（可点“复制完整 JSON”保存）: ${err.message}`, "err");
    return null;
  }
}

// Global Web Serial connect/disconnect monitor
if (navigator.serial) {
  navigator.serial.addEventListener("connect", (ev) => {
    const p = ev.target;
    const t = relMs();
    const info = portInfoObj(p);
    const rec = {
      event: "connect",
      atRelMs: t,
      timestamp: new Date().toISOString(),
      port: info,
      isAppPortObj: p === state.appPort,
    };
    state.serialEvents.push(rec);
    log(`[WebSerial EVENT] connect -> ${info.tag} (isAppPortObj=${rec.isAppPortObj})`);
    if (state.touchExecuted && !state.romPort) {
      state.romPort = p;
      state.romPortInfo = info;
      state.romPortSource = "auto_connect_event";
      state.autoConnectObservedMs = t;
      state.browserRequiredReauth = false;
      updateControls();
    }
    snapshotGetPorts("on_connect_event");
  });

  navigator.serial.addEventListener("disconnect", (ev) => {
    const p = ev.target;
    const t = relMs();
    const info = portInfoObj(p);
    const rec = {
      event: "disconnect",
      atRelMs: t,
      timestamp: new Date().toISOString(),
      port: info,
      isAppPortObj: p === state.appPort,
    };
    state.serialEvents.push(rec);
    log(`[WebSerial EVENT] disconnect -> ${info.tag} (isAppPortObj=${rec.isAppPortObj})`);
    if (p === state.appPort && state.disconnectObservedMs === null) {
      state.disconnectObservedMs = t;
    }
    snapshotGetPorts("on_disconnect_event");
  });
}

// Step 1: Select running-app port (call requestPort FIRST inside user gesture, then run read-only PnP guard!)
els.btnSelect.addEventListener("click", async () => {
  if (state.busy) return;
  state.busy = true;
  updateControls();
  try {
    // Must invoke requestPort() immediately while Chromium transient user activation is live.
    const tReq0 = performance.now();
    const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
    state.appPort = port;
    state.appPortInfo = portInfoObj(port);
    await snapshotGetPorts("after_select_app");
    recordStage(
      "ST1a",
      "选择运行态串口并授权",
      true,
      performance.now() - tReq0,
      `已授权 ${state.appPortInfo.tag}（尚未打开串口）`
    );

    setLifecycle("PRE_CHECK_PNP");
    setStatus("已授权串口，正在执行实验前 Windows PnP 单板安全核验（约数秒）…", "muted");
    const tPnp0 = performance.now();
    state.preTouchPnp = await fetchPnpSnapshot("pre_touch");
    const presentComs = (state.preTouchPnp.espressifNodes || []).filter((n) => n.present && n.comPort);
    const macs = [...new Set(presentComs.map((n) => n.canonicalMac).filter(Boolean))];
    if (macs.length !== 1 || macs[0] !== EXPECTED_CANONICAL_MAC) {
      state.appPort = null;
      state.appPortInfo = null;
      recordStage(
        "ST1b",
        "实验前 Windows PnP 单板核验",
        false,
        performance.now() - tPnp0,
        `安全拦截：当前在位乐鑫 MAC=[${macs.join(", ")}]，预期仅黑白屏 [${EXPECTED_CANONICAL_MAC}]`
      );
      setStatus(`安全拦截：当前在位设备不是唯一目标黑白屏（MAC=${macs.join(",") || "无"}），已清空选择，请检查接线！`, "err");
      setLifecycle("BLOCKED_PRE_CHECK");
      return;
    }
    recordStage(
      "ST1b",
      "实验前 Windows PnP 单板核验",
      true,
      performance.now() - tPnp0,
      `确认唯一黑白屏在位: ${presentComs[0].comPort} (${presentComs[0].usbSerialNumber}, ${presentComs[0].observedUsbMode}, ${presentComs[0].containerId})`
    );

    setLifecycle("APP_PORT_AUTHORIZED");
    setStatus(`已授权运行态端口 ${state.appPortInfo.tag} 且单板核验通过。勾选授权后可点击步骤 2 执行 1200 bps touch。`, "ok");
  } catch (err) {
    log(`步骤 1 取消或失败: ${err.name}: ${err.message}`);
    setStatus(`步骤 1 未完成: ${err.message}`, "err");
    setLifecycle("IDLE");
  } finally {
    state.busy = false;
    updateControls();
  }
});

// Step 2: Execute 1200 bps touch (zero data bytes, zero DTR/RTS reset) & observe re-enumeration
els.btnTouch.addEventListener("click", async () => {
  if (state.busy || !state.appPort || !els.chkAuth1200.checked) return;
  state.busy = true;
  state.touchExecuted = true;
  state.disconnectObservedMs = null;
  state.autoConnectObservedMs = null;
  updateControls();

  const port = state.appPort;
  const tTouch0 = performance.now();
  const relStart = relMs();
  let openOk = false;
  let openErrMsg = null;
  let closeErrMsg = null;

  try {
    setLifecycle("OPENING_1200_BPS");
    log(`开始执行 1200 bps touch -> ${tagPort(port)} (hold=${TOUCH_HOLD_MS} ms, 零数据字节写入, 零 DTR/RTS 复位)`);
    await port.open({ baudRate: 1200 });
    openOk = true;
    setLifecycle("OPENED_1200_BPS");
    await sleep(TOUCH_HOLD_MS);
  } catch (err) {
    openErrMsg = `${err.name}: ${err.message}`;
    log(`open({baudRate:1200}) 异常: ${openErrMsg}`);
  } finally {
    setLifecycle("CLOSING_1200_BPS");
    try {
      await port.close();
    } catch (closeErr) {
      closeErrMsg = `${closeErr.name}: ${closeErr.message}`;
      log(`close() 返回（若设备已瞬断属常见现象）: ${closeErrMsg}`);
    }
  }

  recordStage(
    "ST2a",
    "执行 1200 bps line coding touch",
    openOk,
    performance.now() - tTouch0,
    `open(1200)=${openOk ? "成功" : openErrMsg} | hold=${TOUCH_HOLD_MS}ms | close=${closeErrMsg || "正常关闭"}`
  );

  // Observe Web Serial & Windows PnP re-enumeration over ~6 seconds
  setLifecycle("OBSERVING_REENUMERATION");
  setStatus("已发送 1200 bps touch，正在观测 USB 断开、Windows 重枚举与浏览器 getPorts() 权限状态…", "muted");

  const tWait0 = performance.now();
  await sleep(600);
  await snapshotGetPorts("t_plus_600ms");
  await sleep(1400);
  await snapshotGetPorts("t_plus_2000ms");
  const pnp2s = await fetchPnpSnapshot("post_touch_2s");
  state.postTouchPnpSamples.push(pnp2s);

  await sleep(2000);
  const ports4s = await snapshotGetPorts("t_plus_4s");
  const pnp4s = await fetchPnpSnapshot("post_touch_4s");
  state.postTouchPnpSamples.push(pnp4s);

  // Check if a different already-authorized port appeared in getPorts() even if connect fired earlier
  if (!state.romPort) {
    const otherAuthorized = ports4s.find((p) => p !== state.appPort);
    if (otherAuthorized) {
      state.romPort = otherAuthorized;
      state.romPortInfo = portInfoObj(otherAuthorized);
      state.romPortSource = "auto_getPorts";
      state.browserRequiredReauth = false;
    }
  }

  const romPnpNode = (pnp4s.espressifNodes || []).find(
    (n) => n.present && n.observedUsbMode === "usb_serial_jtag" && n.comPort
  );
  const appStillPresent = (pnp4s.espressifNodes || []).find(
    (n) => n.present && n.observedUsbMode === "tinyusb_cdc" && n.comPort
  );

  const discDelta = state.disconnectObservedMs !== null ? Number((state.disconnectObservedMs - relStart).toFixed(1)) : null;
  const connDelta = state.autoConnectObservedMs !== null ? Number((state.autoConnectObservedMs - relStart).toFixed(1)) : null;

  if (romPnpNode && !state.romPort) {
    state.browserRequiredReauth = true;
    setLifecycle("ROM_ENUMERATED_AWAITING_BROWSER_REAUTH");
    recordStage(
      "ST2b",
      "观测 USB 重枚举与浏览器自动获权",
      true,
      performance.now() - tWait0,
      `disconnect=${discDelta != null ? discDelta + "ms" : "未触发"} | Windows 已枚举 ROM: ${romPnpNode.comPort} (${romPnpNode.usbSerialNumber}, ${romPnpNode.containerId}) | 浏览器 getPorts() 未自动获权 -> 需要二次人工授权`
    );
    setStatus(
      `1200 bps touch 成功进入 ROM（Windows 出现 ${romPnpNode.comPort}，序列号 ${romPnpNode.usbSerialNumber}），但浏览器未自动授予新序列号端口权限。请点击步骤 3 手动授权 ${romPnpNode.comPort}。`,
      "ok"
    );
  } else if (romPnpNode && state.romPort) {
    state.browserRequiredReauth = false;
    setLifecycle("ROM_ENUMERATED_AUTO_AUTHORIZED");
    recordStage(
      "ST2b",
      "观测 USB 重枚举与浏览器自动获权",
      true,
      performance.now() - tWait0,
      `disconnect=${discDelta != null ? discDelta + "ms" : "未触发"} | autoConnect=${connDelta != null ? connDelta + "ms" : "getPorts"} | Windows ROM: ${romPnpNode.comPort} (${romPnpNode.usbSerialNumber}) | 浏览器已自动获权 ${state.romPortInfo.tag}！`
    );
    setStatus(
      `1200 bps touch 成功进入 ROM（${romPnpNode.comPort}），且浏览器自动获权 ${state.romPortInfo.tag}！请直接点击步骤 4 执行只读 ROM SYNC 验证。`,
      "ok"
    );
  } else {
    setLifecycle("REENUMERATION_NOT_OBSERVED");
    recordStage(
      "ST2b",
      "观测 USB 重枚举与浏览器自动获权",
      false,
      performance.now() - tWait0,
      `disconnect=${discDelta != null ? discDelta + "ms" : "未触发"} | 未观测到 USB-Serial/JTAG ROM 口 (TinyUSB 仍在位=${Boolean(appStillPresent)})`
    );
    setStatus("未在 Windows PnP 中观测到 ROM 端口出现，请查看日志并点击步骤 5 归档。", "err");
  }

  state.busy = false;
  updateControls();
});

// Step 3: Manual ROM port authorization (if browser did not auto-grant)
els.btnReauth.addEventListener("click", async () => {
  if (state.busy) return;
  state.busy = true;
  updateControls();
  const t0 = performance.now();
  try {
    const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
    state.romPort = port;
    state.romPortInfo = portInfoObj(port);
    state.romPortSource = "manual_requestPort";
    await snapshotGetPorts("after_manual_reauth_rom");
    setLifecycle("ROM_PORT_MANUALLY_AUTHORIZED");
    recordStage(
      "ST3",
      "手动授权新枚举 ROM 串口",
      true,
      performance.now() - t0,
      `已手动授权 ${state.romPortInfo.tag} (sameObjectAsAppPort=${port === state.appPort})`
    );
    setStatus(`已手动授权 ROM 串口 ${state.romPortInfo.tag}，请点击步骤 4 执行只读 ROM SYNC 与 MAC 校验。`, "ok");
  } catch (err) {
    recordStage("ST3", "手动授权新枚举 ROM 串口", false, performance.now() - t0, `${err.name}: ${err.message}`);
    setStatus(`手动授权取消或失败: ${err.message}`, "err");
  } finally {
    state.busy = false;
    updateControls();
  }
});

// Step 4: Pure ROM SYNC + Chip ID + Base MAC correlation (NO stub, NO register write, NO reset!)
els.btnSync.addEventListener("click", async () => {
  if (state.busy || !state.romPort) return;
  state.busy = true;
  updateControls();

  const port = state.romPort;
  const t0 = performance.now();
  let transport = null;

  try {
    setLifecycle("ROM_READONLY_SYNC");
    const { Transport, ESPLoader } = await import("../../vendor/esptool-js/bundle.js");
    transport = new Transport(port, false);
    const terminal = {
      clean: () => {},
      writeLine: (l) => log(`[esptool-js] ${l}`),
      write: (s) => { if (s && s.trim()) log(`[esptool-js] ${s.trim()}`); },
    };
    const loader = new ESPLoader({
      transport,
      baudrate: 115200,
      romBaudrate: 115200,
      terminal,
    });

    await loader.openAndSync("no_reset", 7);
    const chipObj = await loader.identifyChip();
    loader.applyDetectedChip(chipObj);
    const chipId = await loader.getChipId();
    const mac = String(await loader.chip.readMac(loader)).toLowerCase();
    const canonicalMac = mac.replace(/:/g, "");
    const matchesTarget = canonicalMac === EXPECTED_CANONICAL_MAC && chipId === ESP32S3_CHIP_ID;

    state.romSyncResult = {
      ok: true,
      syncStubDetected: Boolean(loader.syncStubDetected),
      chipId,
      chipName: loader.chip.CHIP_NAME,
      baseMac: mac,
      canonicalMac,
      matchesTargetMonochrome: matchesTarget,
      durationMs: Number((performance.now() - t0).toFixed(1)),
    };

    els.valMacMatch.textContent = matchesTarget
      ? `一致！ROM MAC=${mac} === 实验前 PnP 44B176A32C08`
      : `不匹配！ROM MAC=${mac}`;
    els.valMacMatch.className = matchesTarget ? "ok" : "err";

    recordStage(
      "ST4",
      "只读 ROM SYNC 与 Base MAC 身份关联",
      matchesTarget,
      performance.now() - t0,
      `SYNC 成功 | Chip ID=${chipId} (${loader.chip.CHIP_NAME}) | Base MAC=${mac} | 身份关联一致=${matchesTarget} (零 stub, 零寄存器写入)`
    );
  } catch (err) {
    state.romSyncResult = {
      ok: false,
      error: `${err.name}: ${err.message}`,
      durationMs: Number((performance.now() - t0).toFixed(1)),
    };
    recordStage("ST4", "只读 ROM SYNC 与 Base MAC 身份关联", false, performance.now() - t0, `${err.name}: ${err.message}`);
    setStatus(`只读 ROM SYNC 失败: ${err.message}`, "err");
  } finally {
    if (transport) {
      try {
        await transport.disconnect();
        log("[Step 4] 已正常关闭 ROM 串口（未发任何复位指令）。");
      } catch (closeErr) {
        log(`[Step 4] 关闭 ROM 串口异常: ${closeErr.message}`);
      }
    }
    state.postSyncPnp = await fetchPnpSnapshot("post_rom_sync");
    setLifecycle("B02B1_COMPLETED_ROM_PORT_CLOSED");
    state.busy = false;
    updateControls();
    await archiveToServer();
  }
});

els.btnArchive.addEventListener("click", async () => {
  if (state.busy) return;
  state.busy = true;
  updateControls();
  try {
    await archiveToServer();
  } finally {
    state.busy = false;
    updateControls();
  }
});

els.btnCopy.addEventListener("click", async () => {
  if (!state.lastBundle) return;
  await navigator.clipboard.writeText(JSON.stringify(state.lastBundle, null, 2));
  log("已复制 B-02b-1 完整 JSON 到剪贴板。");
});

els.chkIsolated.addEventListener("change", updateControls);
els.chkAuth1200.addEventListener("change", updateControls);

// Boot
els.valEnv.textContent = `SecureContext=${window.isSecureContext} | WebSerial=${Boolean(navigator.serial)} | UA=${navigator.userAgent}`;
snapshotGetPorts("initial_on_load");
updateControls();
renderStages();
