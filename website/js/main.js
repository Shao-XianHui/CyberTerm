/**
 * CyberTerm Website — Formal UI controller (bilingual zh-CN / en).
 *
 * Strictly decoupled from serial/bootloader/reset/flashing logic:
 * - delegates all hardware state transitions to WebFlashOrchestrator;
 * - renders product copy exclusively from ./product-copy.js (synced from docs/product/);
 * - renders strictly via textContent (no raw HTML injection, zero external requests);
 * - switches language in-place without dropping serial sessions or UI state.
 */

import { formatBytes } from "./firmware.js";
import { PRODUCT_COPY } from "./product-copy.js";
import {
  UI_STRINGS,
  describeDeviceStatus,
  formatBoardDisplayName,
  formatConfirmAckText,
  getRecoveryHint,
  normalizeLang,
  persistLang,
  resolveInitialLang,
} from "./i18n.js";
import {
  OrchestratorState,
  WebFlashOrchestrator,
} from "./core/orchestrator.js";

const els = {
  metaDescription: document.getElementById("meta-description"),
  langZh: document.getElementById("lang-zh"),
  langEn: document.getElementById("lang-en"),
  heroTitleText: document.getElementById("hero-title-text"),
  heroLead: document.getElementById("hero-lead"),
  heroDesc: document.getElementById("hero-desc"),
  heroFacts: document.getElementById("hero-facts"),
  heroCaps: [
    document.getElementById("hero-cap-0"),
    document.getElementById("hero-cap-1"),
    document.getElementById("hero-cap-2"),
  ],
  heroManifesto: document.getElementById("hero-manifesto"),
  boardMono: document.getElementById("board-mono"),
  boardTricolor: document.getElementById("board-tricolor"),
  unsupportedBanner: document.getElementById("unsupported-banner"),
  unsupportedReason: document.getElementById("unsupported-reason"),
  btnConnect: document.getElementById("btn-connect"),
  btnFile: document.getElementById("btn-file"),
  fileInput: document.getElementById("file-input"),
  btnStart: document.getElementById("btn-start"),
  reauthPanel: document.getElementById("reauth-panel"),
  btnAuthorizeRom: document.getElementById("btn-authorize-rom"),
  boardStatus: document.getElementById("board-status"),
  deviceStatus: document.getElementById("device-status"),
  fileStatus: document.getElementById("file-status"),
  feedbackBox: document.getElementById("feedback-box"),
  feedbackTitle: document.getElementById("feedback-title"),
  feedbackDetail: document.getElementById("feedback-detail"),
  errorBox: document.getElementById("error-box"),
  errorTitle: document.getElementById("error-title"),
  errorDetail: document.getElementById("error-detail"),
  recoveryHint: document.getElementById("recovery-hint"),
  confirmPanel: document.getElementById("confirm-panel"),
  confirmBoard: document.getElementById("confirm-board"),
  confirmMac: document.getElementById("confirm-mac"),
  confirmFile: document.getElementById("confirm-file"),
  confirmSha: document.getElementById("confirm-sha"),
  confirmAckText: document.getElementById("confirm-ack-text"),
  confirmBoardAck: document.getElementById("confirm-board-ack"),
  btnConfirmWrite: document.getElementById("btn-confirm-write"),
  btnConfirmCancel: document.getElementById("btn-confirm-cancel"),
  progressPanel: document.getElementById("progress-panel"),
  progressStage: document.getElementById("progress-stage"),
  progressMeta: document.getElementById("progress-meta"),
  progressBarWrap: document.getElementById("progress-bar-wrap"),
  progressBar: document.getElementById("progress-bar"),
  progressNote: document.getElementById("progress-note"),
  metaState: document.getElementById("meta-state"),
  metaDevice: document.getElementById("meta-device"),
  metaVerify: document.getElementById("meta-verify"),
  workbenchDot: document.getElementById("workbench-dot"),
  workbenchStatePill: document.getElementById("workbench-state-pill"),
  logOutput: document.getElementById("log-output"),
  btnCopyLog: document.getElementById("btn-copy-log"),
};

let currentLang = resolveInitialLang(
  globalThis.location,
  null,
  typeof document !== "undefined" ? document.documentElement.lang : ""
);
let latestSnapshot = null;

function applyProductCopy(lang) {
  const copy = PRODUCT_COPY[lang] || PRODUCT_COPY["zh-CN"];
  if (els.heroTitleText) els.heroTitleText.textContent = copy.title;
  if (els.heroLead) els.heroLead.textContent = copy.tagline;
  if (els.heroDesc) els.heroDesc.textContent = copy.summary;
  for (let i = 0; i < els.heroCaps.length; i++) {
    if (els.heroCaps[i] && copy.capabilities[i] !== undefined) {
      els.heroCaps[i].textContent = copy.capabilities[i];
    }
  }
  if (els.heroManifesto) els.heroManifesto.textContent = copy.manifesto;
  if (els.metaDescription) {
    els.metaDescription.setAttribute("content", `${copy.tagline} ${copy.summary}`);
  }
}

function applyLanguage(lang, { persist = false } = {}) {
  currentLang = normalizeLang(lang);
  if (persist) persistLang(currentLang);

  const ui = UI_STRINGS[currentLang] || UI_STRINGS["zh-CN"];
  document.documentElement.lang = currentLang;
  document.title = ui.pageTitle;

  applyProductCopy(currentLang);
  if (els.heroFacts) els.heroFacts.setAttribute("aria-label", ui.factsAriaLabel);

  for (const node of document.querySelectorAll("[data-i18n]")) {
    const key = node.getAttribute("data-i18n");
    if (key && Object.prototype.hasOwnProperty.call(ui, key)) {
      node.textContent = ui[key];
    }
  }

  if (els.langZh) {
    if (currentLang === "zh-CN") els.langZh.setAttribute("aria-current", "page");
    else els.langZh.removeAttribute("aria-current");
  }
  if (els.langEn) {
    if (currentLang === "en") els.langEn.setAttribute("aria-current", "page");
    else els.langEn.removeAttribute("aria-current");
  }

  if (latestSnapshot) render(latestSnapshot);
}

function render(snap) {
  latestSnapshot = snap;
  const ui = UI_STRINGS[currentLang] || UI_STRINGS["zh-CN"];

  const unsupported = !snap.env.supported;
  els.unsupportedBanner.hidden = !unsupported;
  if (unsupported) {
    els.unsupportedReason.textContent = snap.env.reason;
  }

  els.boardMono.checked = snap.boardProfile.id === "rlcd42-mono";
  els.boardTricolor.checked = snap.boardProfile.id === "rlcd42-tricolor";
  els.boardMono.disabled = unsupported || snap.busy;
  els.boardTricolor.disabled = unsupported || snap.busy;

  els.btnConnect.disabled = unsupported || snap.busy;
  els.btnFile.disabled = unsupported || snap.busy;
  els.btnStart.disabled = !snap.canFlash || snap.state === OrchestratorState.AwaitingConfirm;

  const showReauth = snap.state === OrchestratorState.AwaitingRomReauth;
  els.reauthPanel.hidden = !showReauth;
  els.btnAuthorizeRom.disabled = !showReauth || snap.busy;

  const boardLabel = formatBoardDisplayName(snap.boardProfile, currentLang);
  els.boardStatus.textContent = snap.boardProfile.verifiedOnHardware
    ? `${boardLabel}${ui.boardVerifiedSuffix}`
    : `${boardLabel}${ui.boardPendingSuffix}`;

  els.deviceStatus.textContent = describeDeviceStatus(snap, currentLang);

  if (snap.firmware && snap.firmware.ok) {
    els.fileStatus.textContent = `${snap.firmware.fileName} · ${formatBytes(snap.firmware.size)} · ${snap.firmware.versionLabel}`;
  } else if (snap.firmware && !snap.firmware.ok) {
    els.fileStatus.textContent = `${snap.firmware.fileName || ui.fileFallbackName} · ${ui.fileInvalid}`;
  } else {
    els.fileStatus.textContent = ui.fileNotSelected;
  }

  // Feedback box (info / warn / ok)
  if (snap.notice) {
    els.feedbackBox.hidden = false;
    els.feedbackBox.className = `notice ${snap.notice.level === "ok" ? "notice-ok" : "notice-warn"}`;
    els.feedbackTitle.textContent = snap.notice.title;
    els.feedbackDetail.textContent = snap.notice.detail || "";
  } else {
    els.feedbackBox.hidden = true;
  }

  // Error box (never hidden inside details)
  if (snap.error) {
    els.errorBox.hidden = false;
    els.errorTitle.textContent = snap.error.title;
    els.errorDetail.textContent = snap.error.detail || "";
    const hint = getRecoveryHint(snap.error.code, currentLang);
    els.recoveryHint.hidden = !hint;
    els.recoveryHint.textContent = hint;
  } else {
    els.errorBox.hidden = true;
    els.recoveryHint.hidden = true;
    els.recoveryHint.textContent = "";
  }

  // Confirmation panel
  const showConfirm = snap.state === OrchestratorState.AwaitingConfirm && Boolean(snap.confirmBinding);
  els.confirmPanel.hidden = !showConfirm;
  if (showConfirm) {
    els.confirmBoard.textContent = snap.confirmBinding.boardName;
    els.confirmMac.textContent = snap.confirmBinding.mac;
    els.confirmFile.textContent = `${snap.confirmBinding.fileName} (${formatBytes(snap.confirmBinding.fileSize)} · ${snap.confirmBinding.versionLabel})`;
    els.confirmSha.textContent = snap.confirmBinding.fileSha256;
    els.confirmAckText.textContent = formatConfirmAckText(snap.confirmBinding, currentLang);
    els.btnConfirmWrite.disabled = !els.confirmBoardAck.checked;
  } else {
    els.confirmBoardAck.checked = false;
    els.btnConfirmWrite.disabled = true;
  }

  // Progress panel
  const showProgress =
    snap.busy ||
    snap.state === OrchestratorState.AwaitingRomReauth ||
    snap.state === OrchestratorState.Success ||
    snap.state === OrchestratorState.WrittenUnconfirmed;
  els.progressPanel.hidden = !showProgress;
  if (showProgress) {
    els.progressStage.textContent = snap.progress.stageLabel || snap.state;
    els.progressNote.textContent = snap.progress.note || "";
    if (snap.progress.indeterminate) {
      els.progressMeta.textContent = ui.progressInFlight;
      els.progressBar.className = "progress-fill is-indeterminate";
      els.progressBar.style.width = "";
      els.progressBarWrap.removeAttribute("aria-valuenow");
    } else {
      const pct = snap.progress.percent ?? 0;
      els.progressMeta.textContent = `${pct}%`;
      els.progressBar.className = "progress-fill";
      els.progressBar.style.width = `${pct}%`;
      els.progressBarWrap.setAttribute("aria-valuenow", String(pct));
    }
  }

  // Technical details, workbench status indicator & bounded log (strictly textContent)
  els.metaState.textContent = snap.state;
  if (els.workbenchStatePill) els.workbenchStatePill.textContent = snap.state;
  if (els.workbenchDot) els.workbenchDot.setAttribute("data-state", snap.state);
  els.metaDevice.textContent = snap.deviceMeta;
  els.metaVerify.textContent = snap.verifyMeta;
  els.logOutput.textContent = snap.logText;
}

const orchestrator = new WebFlashOrchestrator({ onUpdate: render });
applyLanguage(currentLang, { persist: false });
render(orchestrator.snapshot());

function handleLangSwitch(targetLang, event) {
  const normalized = normalizeLang(targetLang);
  persistLang(normalized);
  if (normalized === currentLang) {
    event.preventDefault();
    return;
  }
  // If a hardware session, firmware selection, or operation is active, switch UI language in-place
  // without reloading the page so the live Web Serial port and session state are never dropped.
  const hasActiveState =
    orchestrator.isBusy() ||
    Boolean(orchestrator.romIdentity) ||
    Boolean(orchestrator.firmware) ||
    orchestrator.state !== OrchestratorState.Idle;
  if (hasActiveState) {
    event.preventDefault();
    applyLanguage(normalized, { persist: true });
  }
  // When completely idle, allow native <a href> navigation between / and /en/ so the URL matches.
}

if (els.langZh) {
  els.langZh.addEventListener("click", (e) => handleLangSwitch("zh-CN", e));
}
if (els.langEn) {
  els.langEn.addEventListener("click", (e) => handleLangSwitch("en", e));
}

els.boardMono.addEventListener("change", () => {
  if (els.boardMono.checked) orchestrator.selectBoard("rlcd42-mono");
});

els.boardTricolor.addEventListener("change", () => {
  if (els.boardTricolor.checked) orchestrator.selectBoard("rlcd42-tricolor");
});

els.btnConnect.addEventListener("click", () => {
  orchestrator.connectDevice();
});

els.btnAuthorizeRom.addEventListener("click", () => {
  orchestrator.authorizeRomPort();
});

els.btnFile.addEventListener("click", () => {
  els.fileInput.value = "";
  els.fileInput.click();
});

els.fileInput.addEventListener("change", async () => {
  const file = els.fileInput.files && els.fileInput.files[0];
  if (!file) return;
  try {
    const buffer = await file.arrayBuffer();
    const bytes = new Uint8Array(buffer);
    await orchestrator.selectFirmwareBytes(bytes, file.name);
  } catch (err) {
    const ui = UI_STRINGS[currentLang] || UI_STRINGS["zh-CN"];
    orchestrator.appendLog(`读取本地固件失败：${err && err.message ? err.message : "未知错误"}`);
    orchestrator.error = {
      code: "FILE_READ_ERROR",
      severity: "error",
      title: ui.fileReadErrorTitle,
      detail: err && err.message ? err.message : ui.fileReadErrorDetail,
    };
    render(orchestrator.snapshot());
  }
});

els.btnStart.addEventListener("click", () => {
  if (orchestrator.requestFlashConfirmation()) {
    els.confirmBoardAck.focus();
  }
});

els.confirmBoardAck.addEventListener("change", () => {
  els.btnConfirmWrite.disabled = !els.confirmBoardAck.checked;
});

els.btnConfirmCancel.addEventListener("click", () => {
  orchestrator.cancelConfirmation();
  els.btnStart.focus();
});

els.btnConfirmWrite.addEventListener("click", () => {
  orchestrator.confirmAndFlash(els.confirmBoardAck.checked);
});

els.btnCopyLog.addEventListener("click", async () => {
  const ui = UI_STRINGS[currentLang] || UI_STRINGS["zh-CN"];
  try {
    await navigator.clipboard.writeText(orchestrator.getLogText());
    els.btnCopyLog.textContent = ui.btnCopyOk;
    setTimeout(() => {
      const latestUi = UI_STRINGS[currentLang] || UI_STRINGS["zh-CN"];
      els.btnCopyLog.textContent = latestUi.btnCopyLog;
    }, 1500);
  } catch (_) {
    els.btnCopyLog.textContent = ui.btnCopyFail;
  }
});

window.addEventListener("beforeunload", (event) => {
  if (orchestrator.isBusy()) {
    event.preventDefault();
    event.returnValue = "";
  }
});
