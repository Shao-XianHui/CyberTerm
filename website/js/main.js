/**
 * CyberTerm Website V0.1 — UI controller.
 * Keeps DOM updates clean, accessible (aria-live, textContent only), and decoupled
 * from serial transport details.
 */

import { formatBytes, validateFirmwareImage } from "./firmware.js";
import { FlashController, State } from "./flasher.js";

const els = {
  unsupportedBanner: document.getElementById("unsupported-banner"),
  unsupportedReason: document.getElementById("unsupported-reason"),
  btnConnect: document.getElementById("btn-connect"),
  btnFile: document.getElementById("btn-file"),
  fileInput: document.getElementById("file-input"),
  btnStart: document.getElementById("btn-start"),
  deviceStatus: document.getElementById("device-status"),
  fileStatus: document.getElementById("file-status"),
  feedbackBox: document.getElementById("feedback-box"),
  feedbackTitle: document.getElementById("feedback-title"),
  feedbackDetail: document.getElementById("feedback-detail"),
  errorBox: document.getElementById("error-box"),
  errorTitle: document.getElementById("error-title"),
  errorDetail: document.getElementById("error-detail"),
  confirmPanel: document.getElementById("confirm-panel"),
  confirmFile: document.getElementById("confirm-file"),
  confirmSha: document.getElementById("confirm-sha"),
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

function render(snap) {
  const unsupported = !snap.env.supported;
  els.unsupportedBanner.hidden = !unsupported;
  if (unsupported) {
    els.unsupportedReason.textContent = snap.env.reason;
  }

  els.btnConnect.disabled = unsupported || snap.busy;
  els.btnFile.disabled = unsupported || snap.busy;
  els.btnStart.disabled = !snap.canStart || snap.state === State.AwaitingConfirmation;

  if (snap.hasPort) {
    els.deviceStatus.textContent = snap.portInfo && snap.portInfo.isEspressif
      ? "已连接（乐鑫 USB 串口，待写入前核验芯片与分区表）"
      : "已连接（已授权串口，写入前将核验芯片与分区表）";
  } else {
    els.deviceStatus.textContent = unsupported ? "当前浏览器不支持直接连接" : "未连接";
  }

  if (snap.firmware && snap.firmware.ok) {
    els.fileStatus.textContent = `${snap.firmware.fileName} · ${formatBytes(snap.firmware.size)} · 已识别为 ${snap.firmware.versionLabel}（黑白屏正式镜像）`;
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
  } else {
    els.errorBox.hidden = true;
  }

  // Confirmation panel
  const showConfirm = snap.state === State.AwaitingConfirmation && Boolean(snap.confirmBinding);
  els.confirmPanel.hidden = !showConfirm;
  if (showConfirm) {
    els.confirmFile.textContent = `${snap.confirmBinding.fileName} (${formatBytes(snap.confirmBinding.fileSize)} · ${snap.confirmBinding.versionLabel})`;
    els.confirmSha.textContent = snap.confirmBinding.fileSha256;
    els.btnConfirmWrite.disabled = !els.confirmBoardAck.checked;
  } else {
    els.confirmBoardAck.checked = false;
    els.btnConfirmWrite.disabled = true;
  }

  // Progress panel
  const showProgress =
    snap.busy ||
    snap.state === State.Success ||
    snap.state === State.WrittenUnconfirmed;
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

  // Technical details & bounded log (strictly textContent to prevent injection)
  els.metaState.textContent = snap.state;
  els.metaDevice.textContent = snap.deviceMeta;
  els.metaVerify.textContent = snap.verifyMeta;
  els.logOutput.textContent = snap.logText;
}

const controller = new FlashController({ onUpdate: render });
render(controller.snapshot());

els.btnConnect.addEventListener("click", () => {
  controller.connectDevice();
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
    const result = await validateFirmwareImage(bytes, file.name);
    controller.setValidatedFirmware(result, result.ok ? bytes : null);
  } catch (err) {
    controller.setValidatedFirmware(
      {
        ok: false,
        code: "FILE_READ_ERROR",
        fileName: file.name,
        reason: "读取本地固件文件失败。",
        detail: err && err.message ? err.message : "请重试选择文件。",
      },
      null
    );
  }
});

els.btnStart.addEventListener("click", () => {
  if (controller.requestConfirmation()) {
    els.confirmBoardAck.focus();
  }
});

els.confirmBoardAck.addEventListener("change", () => {
  els.btnConfirmWrite.disabled = !els.confirmBoardAck.checked;
});

els.btnConfirmCancel.addEventListener("click", () => {
  controller.cancelConfirmation();
  els.btnStart.focus();
});

els.btnConfirmWrite.addEventListener("click", () => {
  controller.confirmAndFlash(els.confirmBoardAck.checked);
});

els.btnCopyLog.addEventListener("click", async () => {
  try {
    await navigator.clipboard.writeText(controller.getLogText());
    els.btnCopyLog.textContent = "已复制";
    setTimeout(() => {
      els.btnCopyLog.textContent = "复制脱敏日志";
    }, 1500);
  } catch (_) {
    els.btnCopyLog.textContent = "复制失败";
  }
});

window.addEventListener("beforeunload", (event) => {
  if (controller.isBusy()) {
    event.preventDefault();
    event.returnValue = "";
  }
});
