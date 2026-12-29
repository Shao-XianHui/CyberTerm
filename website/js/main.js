/**
 * CyberTerm Website — Formal UI controller (Phase E3).
 *
 * Strictly decoupled from serial/bootloader/reset/flashing logic:
 * delegates all hardware state transitions to WebFlashOrchestrator,
 * renders strictly via textContent, and hides low-level protocol noise from end users.
 */

import { formatBytes } from "./firmware.js";
import {
  OrchestratorState,
  WebFlashOrchestrator,
} from "./core/orchestrator.js";

const els = {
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
  logOutput: document.getElementById("log-output"),
  btnCopyLog: document.getElementById("btn-copy-log"),
};

function describeDeviceStatus(snap) {
  if (!snap.env.supported) return "当前浏览器不支持直接连接设备";
  switch (snap.state) {
    case OrchestratorState.Idle:
      return "未连接";
    case OrchestratorState.Connecting:
      return "正在等待选择设备…";
    case OrchestratorState.DetectingMode:
      return "正在自动识别设备运行状态…";
    case OrchestratorState.EnteringBootloader:
      return "正在自动进入固件升级模式（无需按键）…";
    case OrchestratorState.AwaitingRomReauth:
      return "已进入升级模式，请在上方点击“继续选择下载端口”";
    case OrchestratorState.VerifyingDevice:
      return "正在核验设备身份与分区表…";
    case OrchestratorState.ReadyToFlash:
    case OrchestratorState.AwaitingConfirm:
      return snap.romIdentity
        ? `已就绪（${snap.boardProfile.displayName} · MAC ${snap.romIdentity.colonMac}）`
        : "已就绪";
    case OrchestratorState.Flashing:
      return "正在写入新固件（请勿拔线）…";
    case OrchestratorState.VerifyingFlash:
      return "正在校验固件完整性…";
    case OrchestratorState.Resetting:
      return "写入校验完成，正在重启设备…";
    case OrchestratorState.WaitingAppReconnect:
      return "正在等待设备重新连接…";
    case OrchestratorState.VerifyingApp:
      return "设备已重连，正在验证 CyberTerm 启动状态…";
    case OrchestratorState.Success:
      return snap.romIdentity
        ? `升级完成并已恢复运行（MAC ${snap.romIdentity.colonMac}）`
        : "升级完成并已恢复运行";
    case OrchestratorState.WrittenUnconfirmed:
      return "固件已校验写入，请目视确认屏幕已正常启动";
    case OrchestratorState.Error:
      return "连接或操作已停止（可按下方提示恢复后重试）";
    default:
      return "未连接";
  }
}

function getRecoveryHint(errorCode) {
  switch (errorCode) {
    case "PORT_BUSY":
      return "恢复建议：关闭 PuTTY、Tera Term、Arduino IDE 或其他正在连接设备的浏览器标签页，再点击“1. 连接设备”。";
    case "BOOTLOADER_BOUNCE":
    case "BOOTLOADER_NO_TRIGGER":
    case "ROM_TIMEOUT":
      return "恢复建议：可先直接再点击一次“1. 连接设备”；若仍未进入升级模式，请按住设备 BOOT 键不放、短按复位键后松开 BOOT，再点“1. 连接设备”。";
    case "DISCONNECTED":
    case "WRITE_TIMEOUT":
    case "VERIFY_FAILED":
    case "HEADER_READBACK_INVALID":
    case "HEADER_VERSION_MISMATCH":
      return "恢复建议：引导程序与原配置未被擦除。请换用可靠的数据线，按住 BOOT 键重新上电进入下载模式后重新写入。";
    case "BOARD_FIRMWARE_MISMATCH":
    case "BOARD_PROFILE_UNVERIFIED":
    case "DEVICE_MISMATCH":
    case "PARTITION_MISMATCH":
      return "恢复建议：请核对顶部所选设备型号、实际连接的硬件与本地 .bin 固件是否一一对应，切勿混刷不同屏幕版本。";
    default:
      return "";
  }
}

function render(snap) {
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

  els.boardStatus.textContent = snap.boardProfile.verifiedOnHardware
    ? `${snap.boardProfile.displayName}（已实机验证，支持本地升级）`
    : `${snap.boardProfile.displayName}（架构已支持，待三色屏正式固件与分区表实机建档）`;

  els.deviceStatus.textContent = describeDeviceStatus(snap);

  if (snap.firmware && snap.firmware.ok) {
    els.fileStatus.textContent = `${snap.firmware.fileName} · ${formatBytes(snap.firmware.size)} · ${snap.firmware.versionLabel}`;
  } else if (snap.firmware && !snap.firmware.ok) {
    els.fileStatus.textContent = `${snap.firmware.fileName || "已选文件"} · 未通过校验`;
  } else {
    els.fileStatus.textContent = "未选择";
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
    const hint = getRecoveryHint(snap.error.code);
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
    els.confirmAckText.textContent = `我已核对实物为 ${snap.confirmBinding.boardName}（MAC ${snap.confirmBinding.mac}），且与所选固件一致。`;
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
      els.progressMeta.textContent = "进行中";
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

  // Technical details & bounded log (strictly textContent)
  els.metaState.textContent = snap.state;
  els.metaDevice.textContent = snap.deviceMeta;
  els.metaVerify.textContent = snap.verifyMeta;
  els.logOutput.textContent = snap.logText;
}

const orchestrator = new WebFlashOrchestrator({ onUpdate: render });
render(orchestrator.snapshot());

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
    orchestrator.appendLog(`读取本地固件失败：${err && err.message ? err.message : "未知错误"}`);
    orchestrator.error = {
      code: "FILE_READ_ERROR",
      severity: "error",
      title: "读取本地固件文件失败",
      detail: err && err.message ? err.message : "请重试选择 .bin 文件。",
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
  try {
    await navigator.clipboard.writeText(orchestrator.getLogText());
    els.btnCopyLog.textContent = "已复制";
    setTimeout(() => {
      els.btnCopyLog.textContent = "复制脱敏日志";
    }, 1500);
  } catch (_) {
    els.btnCopyLog.textContent = "复制失败";
  }
});

window.addEventListener("beforeunload", (event) => {
  if (orchestrator.isBusy()) {
    event.preventDefault();
    event.returnValue = "";
  }
});
