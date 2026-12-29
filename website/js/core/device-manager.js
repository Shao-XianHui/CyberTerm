/**
 * CyberTerm Web Flash — DeviceManager
 *
 * Responsibilities:
 * - Independent board profile resolution (monochrome vs tricolor ESP32-S3).
 * - Cross-mode MAC normalization (TinyUSB 12-hex "44B176A32C08" <-> USJ/eFuse "44:b1:76:a3:2c:08").
 * - Fail-closed physical device identity correlation across USB mode transitions.
 */

import {
  BOARD_PROFILES,
  ESP32S3_CHIP_ID,
  ESP32S3_SHARED_PID,
  ESPRESSIF_VID,
} from "./esp32s3-constants.js";

export function normalizeMac(raw) {
  if (typeof raw !== "string") return null;
  const cleaned = raw.replace(/[^0-9a-fA-F]/g, "").toLowerCase();
  return cleaned.length === 12 ? cleaned : null;
}

export function formatColonMac(raw) {
  const canon = normalizeMac(raw);
  if (!canon) return null;
  return canon.match(/.{2}/g).join(":");
}

export function classifyUsbPortInfo(info = {}) {
  const vid = info.usbVendorId ?? null;
  const pid = info.usbProductId ?? null;
  const isEspressif = vid === ESPRESSIF_VID;
  const isSharedS3Pid = isEspressif && pid === ESP32S3_SHARED_PID;
  return {
    usbVendorId: vid,
    usbProductId: pid,
    vidHex: vid != null ? `0x${vid.toString(16).padStart(4, "0")}` : null,
    pidHex: pid != null ? `0x${pid.toString(16).padStart(4, "0")}` : null,
    isEspressif,
    isSharedS3Pid,
    // Never infer running vs ROM mode from VID/PID alone (Phase A & B-01 verified).
    modeHint: "unknown_requires_probe",
  };
}

export class DeviceManager {
  constructor(initialBoardId = "rlcd42-mono") {
    this.boardId = BOARD_PROFILES[initialBoardId] ? initialBoardId : "rlcd42-mono";
    this.anchoredCanonicalMac = null;
    this.lastObservedMode = "unknown"; // "unknown" | "app" | "rom"
    this.lastChipInfo = null;
  }

  getBoardProfile(boardId = this.boardId) {
    const profile = BOARD_PROFILES[boardId];
    if (!profile) {
      throw new Error(`Unsupported CyberTerm board profile: ${boardId}`);
    }
    return profile;
  }

  setBoardProfile(boardId) {
    const profile = this.getBoardProfile(boardId);
    if (profile.id !== this.boardId) {
      this.boardId = profile.id;
      this.resetIdentityAnchor();
    }
    return profile;
  }

  resetIdentityAnchor() {
    this.anchoredCanonicalMac = null;
    this.lastObservedMode = "unknown";
    this.lastChipInfo = null;
  }

  /**
   * Verify chip ID and correlate observed ROM Base MAC against any prior session anchor
   * (or explicit expectedCanonicalMac). Fails closed on cross-board mismatch.
   */
  verifyAndAnchorRomIdentity({ chipId, baseMac, expectedCanonicalMac = null }) {
    const profile = this.getBoardProfile();
    if (chipId !== profile.chipId || chipId !== ESP32S3_CHIP_ID) {
      return {
        ok: false,
        code: "WRONG_CHIP",
        reason: `检测到芯片 ID=${chipId}，与目标 ESP32-S3 (ID=${profile.chipId}) 不匹配。`,
      };
    }

    const observedCanon = normalizeMac(baseMac);
    if (!observedCanon) {
      return {
        ok: false,
        code: "INVALID_MAC",
        reason: `读取到的芯片 MAC 格式无效：${String(baseMac)}`,
      };
    }

    const expected = normalizeMac(expectedCanonicalMac) || this.anchoredCanonicalMac;
    if (expected && expected !== observedCanon) {
      return {
        ok: false,
        code: "DEVICE_MISMATCH",
        reason: `设备身份不一致：预期 ${formatColonMac(expected)}，实际连接 ${formatColonMac(observedCanon)}，已拒绝继续以防误烧。`,
        expectedMac: formatColonMac(expected),
        observedMac: formatColonMac(observedCanon),
      };
    }

    this.anchoredCanonicalMac = observedCanon;
    this.lastObservedMode = "rom";
    this.lastChipInfo = {
      chipId,
      canonicalMac: observedCanon,
      colonMac: formatColonMac(observedCanon),
      boardId: profile.id,
    };

    return {
      ok: true,
      canonicalMac: observedCanon,
      colonMac: formatColonMac(observedCanon),
      matchedExistingAnchor: Boolean(expected),
    };
  }
}
