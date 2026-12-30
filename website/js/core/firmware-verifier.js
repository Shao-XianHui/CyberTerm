/**
 * CyberTerm Web Flash — FirmwareVerifier
 *
 * Three-layer verification discipline:
 *   Layer A (Pre-flash): Validate local .bin against board profile, chip ID, esp_app_desc_t,
 *                        segment XOR/SHA-256, and partition table SHA-256.
 *   Layer B (In-ROM):    Compare device SPI_FLASH_MD5 against local MD5 and verify 0x10000
 *                        readback esp_app_desc_t matches local image metadata.
 *   Layer C (Post-boot): Never equate USB re-enumeration to app boot success. Open the newly
 *                        reconnected running-app port and execute non-destructive VT100 DSR
 *                        liveness probe (ESC[5;1H ESC[6n -> ESC[5;1R]).
 */

import {
  ESP_APP_DESC_MAGIC,
  ESP_IMAGE_MAGIC,
  validateFirmwareImage,
  validatePartitionTable,
} from "../firmware.js";

const DSR_PROBE_BYTES = new Uint8Array([0x1b, 0x5b, 0x35, 0x3b, 0x31, 0x48, 0x1b, 0x5b, 0x36, 0x6e]);
const DSR_EXPECTED = "\x1b[5;1R";

function defaultSleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export function parseEspAppHeader(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < 288) {
    return { valid: false, reason: "应用头长度不足 288 字节" };
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const imageMagic = bytes[0];
  const chipId = view.getUint16(12, true);
  const appDescMagic = view.getUint32(32, true);
  const readStr = (off, len) => {
    let end = off;
    while (end < off + len && end < bytes.length && bytes[end] !== 0) end++;
    return new TextDecoder().decode(bytes.subarray(off, end));
  };
  return {
    valid: imageMagic === ESP_IMAGE_MAGIC && appDescMagic === ESP_APP_DESC_MAGIC,
    imageMagic,
    chipId,
    appDescMagic,
    version: readStr(48, 32),
    projectName: readStr(80, 32),
    compileTime: readStr(112, 16),
    compileDate: readStr(128, 16),
    idfVer: readStr(144, 32),
  };
}

export class FirmwareVerifier {
  constructor({ sleep = defaultSleep, now = () => Date.now() } = {}) {
    this.sleep = sleep;
    this.now = now;
  }

  /**
   * Layer A: Validate local firmware image against the selected board profile.
   */
  async validateLocalImage(bytes, fileName, boardProfile, options = {}) {
    const allowUnlisted = Boolean(options.allowUnlisted);
    const res = await validateFirmwareImage(bytes, fileName, { allowUnlisted });
    if (!res.ok) return res;

    // Cross-board guard in BOTH directions using both release allowlist AND embedded CTFW1 tag.
    const declaredBoard = res.ctfw1?.boardId || res.release?.board || null;
    if (declaredBoard && declaredBoard !== boardProfile.id) {
      const isMonoImage = declaredBoard === "rlcd42-mono";
      return {
        ok: false,
        code: "BOARD_FIRMWARE_MISMATCH",
        fileName,
        size: bytes.length,
        reason: isMonoImage
          ? `所选镜像 (${res.versionLabel}) 为黑白屏专用固件，禁止写入三色屏。`
          : `所选镜像 (${res.versionLabel}) 为三色屏 (4.2C) 专用固件，禁止写入黑白屏。`,
        detail: "黑白屏（Mono）与三色屏（4.2C）固件及分区布局互不兼容，请重新选择匹配目标板型的镜像。",
      };
    }

    const appHeader = parseEspAppHeader(bytes);
    return {
      ...res,
      targetBoardId: boardProfile.id,
      appHeader,
    };
  }

  /**
   * Layer A (Device-side): Verify device 0x8000 partition table matches either the
   * board's verified legacy baseline (<= V2.5) or the unified V2.6+ 4 MiB OTA layout.
   */
  async verifyDevicePartitionTable(partitionBytes, boardProfile) {
    if (!boardProfile.expectedPartitionSha256) {
      return {
        ok: false,
        code: "BOARD_PROFILE_UNVERIFIED",
        reason: `${boardProfile.displayName} 尚未完成实机分区表基线建档，已拒绝写入。`,
        detail: "需完成独立只读核验并登记分区表 SHA-256 后启用烧写。",
      };
    }
    if (boardProfile.unifiedPartitionSha256) {
      const unifiedCheck = await validatePartitionTable(partitionBytes, {
        expectedSha256: boardProfile.unifiedPartitionSha256,
        expectedSlotSize: boardProfile.unifiedSlotSize || 4 * 1024 * 1024,
        boardDisplayName: `${boardProfile.displayName}（V2.6+ 统一 4 MiB 分区）`,
      });
      if (unifiedCheck.ok) {
        return unifiedCheck;
      }
    }
    const check = await validatePartitionTable(partitionBytes, {
      expectedSha256: boardProfile.expectedPartitionSha256,
      expectedSlotSize: boardProfile.slotSize || boardProfile.appMaxSize,
      boardDisplayName: boardProfile.displayName,
    });
    if (!check.ok) return check;
    if (check.sha256 !== boardProfile.expectedPartitionSha256) {
      return {
        ok: false,
        code: "PARTITION_MISMATCH",
        sha256: check.sha256,
        reason: "设备分区表摘要与目标板型基线不一致，已拒绝写入。",
        detail: `实测 ${check.sha256.slice(0, 12)}… ≠ 预期 ${boardProfile.expectedPartitionSha256.slice(0, 12)}…`,
      };
    }
    return check;
  }

  /**
   * Enforce strict version-to-layout matching:
   * - V2.6+ firmware requires unified ct_16m_ota4m_v1 layout (browser never migrates partitions).
   * - <= V2.5 firmware requires legacy board layout (no downgrade onto unified layout).
   */
  verifyFirmwareLayoutCompatibility(localFirmware, flashMeta) {
    if (!localFirmware || !flashMeta?.layout) return { ok: true };
    const fwUnified = Boolean(localFirmware.requiresUnifiedLayout);
    const devUnified = flashMeta.layout === "unified_v26";
    if (fwUnified && !devUnified) {
      return {
        ok: false,
        code: "LAYOUT_MIGRATION_REQUIRED",
        reason: "当前设备仍为历史分区布局，无法直接写入 V2.6+ 固件。",
        detail:
          "网站烧录工具不执行分区表迁移。请先在 PC 端使用 .\\cyberterm.ps1 Migrate 完成一次性备份与分区迁移，再升级 V2.6+。",
      };
    }
    if (!fwUnified && devUnified) {
      return {
        ok: false,
        code: "LAYOUT_DOWNGRADE_BLOCKED",
        reason: "当前设备已迁移至 V2.6 统一分区布局，已拒绝写入 V2.5 及以下历史固件。",
        detail: "请选择 V2.6+ 统一分区固件；如需回退旧布局，请使用本地命令行 RestoreFlash 恢复完整备份。",
      };
    }
    return { ok: true };
  }

  /**
   * Layer B: Verify device SPI_FLASH_MD5 and 0x10000 esp_app_desc_t header readback.
   */
  verifyDeviceFlashResult({ localFirmware, deviceMd5, readbackHeaderBytes }) {
    if (!deviceMd5 || deviceMd5.toLowerCase() !== String(localFirmware.md5 || "").toLowerCase()) {
      return {
        ok: false,
        code: "VERIFY_FAILED",
        reason: "设备端 SPI_FLASH_MD5 校验失败。",
        detail: `芯片返回 ${deviceMd5 || "空"} ≠ 本地 ${localFirmware.md5}`,
      };
    }

    let readbackHeader = null;
    if (readbackHeaderBytes instanceof Uint8Array && readbackHeaderBytes.length >= 288) {
      readbackHeader = parseEspAppHeader(readbackHeaderBytes);
      if (!readbackHeader.valid) {
        return {
          ok: false,
          code: "HEADER_READBACK_INVALID",
          reason: "回读 0x10000 应用头魔数无效。",
          detail: "Flash 写入可能损坏，请重新进入下载模式写入。",
        };
      }
      if (
        localFirmware.appHeader?.valid &&
        (readbackHeader.version !== localFirmware.appHeader.version ||
          readbackHeader.projectName !== localFirmware.appHeader.projectName)
      ) {
        return {
          ok: false,
          code: "HEADER_VERSION_MISMATCH",
          reason: "回读 0x10000 应用描述头与本地镜像不一致。",
          detail: `设备=${readbackHeader.projectName}/${readbackHeader.version}，本地=${localFirmware.appHeader.projectName}/${localFirmware.appHeader.version}`,
        };
      }
    }

    return {
      ok: true,
      deviceMd5: deviceMd5.toLowerCase(),
      readbackHeader,
    };
  }

  /**
   * Layer C: Probe newly reconnected running-app port with VT100 DSR (ESC[5;1H ESC[6n -> ESC[5;1R]).
   * Never throws; returns structured liveness verdict so caller honestly distinguishes
   * Success vs WrittenUnconfirmed.
   */
  async probeRunningApplication(appPort, { timeoutMs = 2500, settleMs = 600 } = {}) {
    if (!appPort || typeof appPort.open !== "function") {
      return { alive: false, reason: "NO_RECONNECTED_PORT", rawResponse: "" };
    }
    if (settleMs > 0) await this.sleep(settleMs);

    let opened = false;
    let writer = null;
    let reader = null;
    let received = "";

    try {
      await appPort.open({ baudRate: 115200 });
      opened = true;

      if (!appPort.writable || !appPort.readable) {
        return { alive: false, reason: "PORT_STREAMS_UNAVAILABLE", rawResponse: "" };
      }

      writer = appPort.writable.getWriter();
      await writer.write(DSR_PROBE_BYTES);
      writer.releaseLock();
      writer = null;

      reader = appPort.readable.getReader();
      const deadline = this.now() + timeoutMs;
      while (this.now() < deadline) {
        const remaining = Math.max(40, deadline - this.now());
        const chunk = await Promise.race([
          reader.read(),
          this.sleep(remaining).then(() => ({ timeout: true })),
        ]);
        if (chunk.timeout || chunk.done) break;
        if (chunk.value) {
          received += new TextDecoder().decode(chunk.value);
          if (received.includes(DSR_EXPECTED)) {
            return { alive: true, reason: "DSR_OK", rawResponse: received };
          }
        }
      }
      return { alive: false, reason: "DSR_TIMEOUT", rawResponse: received };
    } catch (err) {
      return {
        alive: false,
        reason: err?.name ? `${err.name}: ${err.message}` : "PROBE_ERROR",
        rawResponse: received,
      };
    } finally {
      if (writer) {
        try {
          writer.releaseLock();
        } catch (_) {}
      }
      if (reader) {
        try {
          await reader.cancel();
        } catch (_) {}
        try {
          reader.releaseLock();
        } catch (_) {}
      }
      if (opened) {
        try {
          await appPort.close();
        } catch (_) {}
      }
    }
  }
}
