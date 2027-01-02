/**
 * CyberTerm Website V0.1 — Local firmware & partition validation module.
 * Pure ES module with zero external dependencies (runs in browsers and Node.js).
 */

export const BOARD_NAME = "Waveshare ESP32-S3-RLCD-4.2 (黑白非触摸屏)";
export const APP_OFFSET = 0x10000;
export const APP_MAX_SIZE = 3 * 1024 * 1024; // 3,145,728 B (legacy <= V2.5 app3M_fat9M_16MB)
export const UNIFIED_APP_MAX_SIZE = 4 * 1024 * 1024; // 4,194,304 B (V2.6+ ct_16m_ota4m_v1)
export const PARTITION_OFFSET = 0x8000;
export const PARTITION_SIZE = 0xC00; // 3,072 B
export const EXPECTED_PARTITION_SHA256 =
  "ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9";
export const EXPECTED_42C_PARTITION_SHA256 =
  "4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9";
export const EXPECTED_42C_BOOTLOADER_SHA256 =
  "8d43366a78d2b1dda31a27dd18c7b59af95e40520006ff3a12460bcdd031100c";
export const EXPECTED_UNIFIED_PARTITION_SHA256 =
  "fa6af7e15a821c0a02e7652837367638dce3574475e03b625c08ab6014457600";
export const UNIFIED_LAYOUT_ID = "ct_16m_ota4m_v1";

export function isUnifiedVersion(version) {
  if (typeof version !== "string") return false;
  const m = version.match(/^V(\d+)\.(\d+)(?:\.(\d+))?/);
  if (!m) return false;
  const major = Number(m[1]);
  const minor = Number(m[2]);
  return major > 2 || (major === 2 && minor >= 6);
}

export const ESP_IMAGE_MAGIC = 0xE9;
export const ESP32S3_CHIP_ID = 9;
export const ESP_APP_DESC_MAGIC = 0xABCD5432;
export const PARTITION_ENTRY_MAGIC = 0x50AA;

const CTFW1_PREFIX = "CTFW1|";
const CTFW1_REGEX = /^CTFW1\|(V[0-9]+\.[0-9]+(?:\.[0-9]+)?(?:-dev)?)\|(Mono|4\.2C)\|([0-9a-f]{40}|unknown)\|([01])\|([01])([01])(?:([01])([01])?)?$/;
const CTFW1_BOARD_TO_ID = Object.freeze({
  Mono: "rlcd42-mono",
  "4.2C": "rlcd42-tricolor",
});

/**
 * Conservative local allowlist of reviewed CyberTerm release images
 * sourced from build/README.md. Used strictly for local safety verification,
 * never for online firmware selection or remote download.
 */
export const KNOWN_RELEASE_IMAGES = Object.freeze({
  a21b31a98d7b171b1be7e7181064efe17af0fe9f4cb67f85c281abd961ca97d1: {
    version: "V0.5",
    size: 942528,
    board: "rlcd42-mono",
  },
  "02d7f16a280414c141128fea74a3877141e115eb93af537e356084aeecc7875a": {
    version: "V1.0",
    size: 1665552,
    board: "rlcd42-mono",
  },
  cc318ed98871743135590a9880b552d8edde5a88c5afb1c0910920ea89261ec0: {
    version: "V1.1",
    size: 1891872,
    board: "rlcd42-mono",
  },
  "426720ff48112f43f810dd0f2cedee70cba52926ec99d7522bfa0fd3933093d8": {
    version: "V1.3",
    size: 1935360,
    board: "rlcd42-mono",
  },
  b987e432e2293111f2c95b03c5d0bb928a3d25275604c6b4133b6615b0907ef4: {
    version: "V1.4",
    size: 1941984,
    board: "rlcd42-mono",
  },
  cecdde87e1f754844ff5812b53ba4c7c50b033b3fec99859bc49be2a4af81db5: {
    version: "V1.5",
    size: 2010864,
    board: "rlcd42-mono",
  },
  ea88123d9e02bf35385dd48f7faecb31b930052b2649e79cc43ea76992bec7e3: {
    version: "V1.6",
    size: 2019840,
    board: "rlcd42-mono",
  },
  "93f56475a0fc0711c8177765a829082e5edd96e8b73e38a8104b5c592934c8ff": {
    version: "V1.7",
    size: 2020592,
    board: "rlcd42-mono",
  },
  "725b4f6e94eda40815c1235ea80eb80ff8fd17793bdd0257eec50c40f51fba47": {
    version: "V1.8",
    size: 2033664,
    board: "rlcd42-mono",
  },
  e1cc6a71b613b9a0619de2bc3f138e46beb72de2a1d9944122ed5039b66b329a: {
    version: "V1.9.1",
    size: 2043696,
    board: "rlcd42-mono",
  },
  d606e54175b4e932a170c9174d454d7cf0a317b604c71a2543bd051635978cf6: {
    version: "V1.9.2",
    size: 2084128,
    board: "rlcd42-mono",
  },
  "2d329049e526de78abab51089fa0058be28236d8b58d9f3688a0e6aab388c59b": {
    version: "V1.9.3",
    size: 2103296,
    board: "rlcd42-mono",
  },
  "16a014e410589d9d647cff314a410541d701604446dd63f0dff6e9f37d920330": {
    version: "V1.9.4",
    size: 2116480,
    board: "rlcd42-mono",
  },
  "8300eff81daf9b06d64dd2f53388fbf60d26b18a23721aebecea9e60770dcdc3": {
    version: "V1.9.5",
    size: 2138304,
    board: "rlcd42-mono",
  },
  // V2.1 dual-board paired releases archived in build/ (commit 9931ec69)
  ccf757ca49f83aae359eb6c4039e1e20717c370dda2f66696f45905ad3df3d4b: {
    version: "V2.1-Mono",
    size: 2158704,
    board: "rlcd42-mono",
  },
  "9e509d6fd51c7aeafebddcb86507e60ac54ff570adc750cd0c96d5f30b759064": {
    version: "V2.1-4.2C",
    size: 2157840,
    board: "rlcd42-tricolor",
  },
  // V2.3 dual-board paired releases archived in build/ (commit d410acbb)
  "1a33166cb92b7942aa714ec9066634e25b255129d7c076d20d05edad295182c6": {
    version: "V2.3-Mono",
    size: 2202800,
    board: "rlcd42-mono",
  },
  de6c26e78fabf54679d2092425af66640de0e95be5471d4fa72cd82ec8828461: {
    version: "V2.3-4.2C",
    size: 2201952,
    board: "rlcd42-tricolor",
  },
  // V2.4 dual-board paired releases archived in build/ (commit 8dd31830)
  "02361bc9c959fa828f42483e52279215877c593ab18bc8557239f3ba4b8855b4": {
    version: "V2.4-Mono",
    size: 2222768,
    board: "rlcd42-mono",
  },
  "39ddf3e153883b4024bbf4e63375af9cc6e9ca1df4abfb80b1f81e2ffd173939": {
    version: "V2.4-4.2C",
    size: 2221872,
    board: "rlcd42-tricolor",
  },
  // V2.5 dual-board paired releases archived in build/ (commit b3c0269c)
  f822fd874b6c7dc95a0071815445fa8f277cac251d712ba234c19114b27b1b62: {
    version: "V2.5-Mono",
    size: 2222480,
    board: "rlcd42-mono",
  },
  "903a5495a8df51a4bf550c091faaf5cc9294ac333f7766924b518b841de42a80": {
    version: "V2.5-4.2C",
    size: 2221584,
    board: "rlcd42-tricolor",
  },
  // V2.7 dual-board paired releases archived in build/ (commit 70282fdb, unified 4 MiB ct_16m_ota4m_v1)
  "8409726c3dc90fdd588f956e50c6d4e9a3ae0011fea0b3c856a08795aebbc07c": {
    version: "V2.7-Mono",
    size: 2227232,
    board: "rlcd42-mono",
  },
  "6939f850e561d403b341ac987752fa9d0b067b44671864e54ee9087a7b2f244f": {
    version: "V2.7-4.2C",
    size: 2226448,
    board: "rlcd42-tricolor",
  },
  // V3.0, tested pair from 300c0b7, ct_16m_ota4m_v1.
  "538187fba866752685017021804eb26937f6fe5a1f7502a950bd79df8d992188": {
    version: "V3.0-Mono",
    size: 2237024,
    board: "rlcd42-mono",
  },
  "edf5cb93425f013057bbf85254db09675e79d73ae17704b180ff4818ccc18614": {
    version: "V3.0-4.2C",
    size: 2238048,
    board: "rlcd42-tricolor",
  },
  // V3.2, paired release from 1319326, ct_16m_ota4m_v1 (+ping +scp +sshd +tunnel).
  "0c739af1cd35b4daef3576c112b19565eb89dbd60f674c863e74b09556c84e10": {
    version: "V3.2-Mono",
    size: 2344928,
    board: "rlcd42-mono",
  },
  "1c587ddc67cc946a0bb8d5b6110856858e711391f7e35704c3fa9e480ad68068": {
    version: "V3.2-4.2C",
    size: 2345888,
    board: "rlcd42-tricolor",
  },
  // V3.2.1, paired release from 9382b77, ct_16m_ota4m_v1 (+ping +scp +sshd +tunnel).
  "0bdf9f82356ab50dbf0d22a57a4caec52a7c2a88e544e4b150eaed8bf948adb4": {
    version: "V3.2.1-Mono",
    size: 2345040,
    board: "rlcd42-mono",
  },
  "1233152592710486c73130bdbc0f20985894f1276ceb2a840e6bd790c0a3eacf": {
    version: "V3.2.1-4.2C",
    size: 2345968,
    board: "rlcd42-tricolor",
  },
});

/**
 * Parse embedded V2.1+ CyberTerm firmware identity marker from DROM segment 0:
 *   CTFW1|<version>|<Mono|4.2C>|<40-hex-commit|unknown>|<dirty:0|1>|<ping:0|1><scp:0|1>\0
 * Matches origin/main:CyberTerm/tools/firmware.py exactly.
 */
export function parseCtfw1Identity(dromBytes, fullImageBytes = null) {
  if (!(dromBytes instanceof Uint8Array) || dromBytes.length < 16) return null;
  const prefix = [0x43, 0x54, 0x46, 0x57, 0x31, 0x7c]; // "CTFW1|"
  const findAll = (haystack) => {
    const hits = [];
    for (let i = 0; i <= haystack.length - prefix.length; i++) {
      let ok = true;
      for (let k = 0; k < prefix.length; k++) {
        if (haystack[i + k] !== prefix[k]) {
          ok = false;
          break;
        }
      }
      if (ok) hits.push(i);
    }
    return hits;
  };
  const dromHits = findAll(dromBytes);
  if (dromHits.length === 0) return null;
  if (dromHits.length > 1) return { malformed: true, reason: "DUPLICATE_CTFW1_IN_DROM" };
  if (fullImageBytes && findAll(fullImageBytes).length !== 1) {
    return { malformed: true, reason: "DUPLICATE_CTFW1_IN_IMAGE" };
  }
  const start = dromHits[0];
  let end = start;
  while (end < dromBytes.length && end - start < 160 && dromBytes[end] !== 0) end++;
  if (end >= dromBytes.length || dromBytes[end] !== 0) {
    return { malformed: true, reason: "UNTERMINATED_CTFW1" };
  }
  const raw = new TextDecoder().decode(dromBytes.subarray(start, end));
  const m = raw.match(CTFW1_REGEX);
  if (!m) return { malformed: true, reason: "INVALID_CTFW1_FORMAT", raw };
  const [, version, board, commit, dirty, ping, scp, sshd, tunnel] = m;
  const features = { ping: ping === "1", scp: scp === "1" };
  if (sshd !== undefined) features.sshd = sshd === "1";
  if (tunnel !== undefined) features.tunnel = tunnel === "1";
  return {
    malformed: false,
    raw,
    version,
    board,
    boardId: CTFW1_BOARD_TO_ID[board],
    commit,
    dirty: dirty === "1",
    features,
  };
}

export function bytesToHex(bytes) {
  let out = "";
  for (let i = 0; i < bytes.length; i++) {
    out += bytes[i].toString(16).padStart(2, "0");
  }
  return out;
}

export async function sha256Hex(bytes) {
  const buf = await globalThis.crypto.subtle.digest("SHA-256", bytes);
  return bytesToHex(new Uint8Array(buf));
}

export function padTo4(bytes) {
  const rem = bytes.length % 4;
  if (rem === 0) return bytes;
  const padded = new Uint8Array(bytes.length + (4 - rem));
  padded.set(bytes, 0);
  padded.fill(0xFF, bytes.length);
  return padded;
}

/**
 * Pure RFC 1321 MD5 for explicit local vs device SPI_FLASH_MD5 comparison.
 */
export function md5Hex(input) {
  const data = input instanceof Uint8Array ? input : new Uint8Array(input);
  const bitLen = data.length * 8;
  const paddedLen = (((data.length + 8) >> 6) + 1) << 6;
  const buf = new Uint8Array(paddedLen);
  buf.set(data, 0);
  buf[data.length] = 0x80;
  const view = new DataView(buf.buffer);
  view.setUint32(paddedLen - 8, bitLen >>> 0, true);
  view.setUint32(paddedLen - 4, Math.floor(bitLen / 0x100000000) >>> 0, true);

  const s = [
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
  ];
  const K = new Uint32Array(64);
  for (let i = 0; i < 64; i++) {
    K[i] = Math.floor(Math.abs(Math.sin(i + 1)) * 0x100000000) >>> 0;
  }

  let a0 = 0x67452301;
  let b0 = 0xEFCDAB89;
  let c0 = 0x98BADCFE;
  let d0 = 0x10325476;

  for (let offset = 0; offset < paddedLen; offset += 64) {
    const M = new Uint32Array(16);
    for (let j = 0; j < 16; j++) {
      M[j] = view.getUint32(offset + j * 4, true);
    }
    let A = a0;
    let B = b0;
    let C = c0;
    let D = d0;
    for (let i = 0; i < 64; i++) {
      let F, g;
      if (i < 16) {
        F = (B & C) | (~B & D);
        g = i;
      } else if (i < 32) {
        F = (D & B) | (~D & C);
        g = (5 * i + 1) % 16;
      } else if (i < 48) {
        F = B ^ C ^ D;
        g = (3 * i + 5) % 16;
      } else {
        F = C ^ (B | ~D);
        g = (7 * i) % 16;
      }
      F = (F + A + K[i] + M[g]) >>> 0;
      A = D;
      D = C;
      C = B;
      B = (B + ((F << s[i]) | (F >>> (32 - s[i])))) >>> 0;
    }
    a0 = (a0 + A) >>> 0;
    b0 = (b0 + B) >>> 0;
    c0 = (c0 + C) >>> 0;
    d0 = (d0 + D) >>> 0;
  }

  const out = new Uint8Array(16);
  const outView = new DataView(out.buffer);
  outView.setUint32(0, a0, true);
  outView.setUint32(4, b0, true);
  outView.setUint32(8, c0, true);
  outView.setUint32(12, d0, true);
  return bytesToHex(out);
}

export function formatBytes(n) {
  if (!Number.isFinite(n) || n < 0) return "0 B";
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KiB`;
  return `${(n / (1024 * 1024)).toFixed(2)} MiB (${n.toLocaleString("en-US")} B)`;
}

/**
 * Inspect and strictly validate an ESP32-S3 CyberTerm application image.
 * Refuses empty files, oversized files, wrong chip ID, merged/bootloader images,
 * corrupt segment structures, bad XOR/SHA-256 checksums, and (by default)
 * images not present in the conservative reviewed monochrome release allowlist.
 */
export async function validateFirmwareImage(bytes, fileName = "", options = {}) {
  const allowUnlisted = Boolean(options.allowUnlisted);
  const fail = (code, reason, detail = "") => ({
    ok: false,
    code,
    reason,
    detail,
    fileName,
    size: bytes ? bytes.length : 0,
  });

  if (!(bytes instanceof Uint8Array) || bytes.length === 0) {
    return fail("EMPTY_FILE", "所选固件文件为空。", "请选择有效的 CyberTerm .bin 应用镜像。");
  }
  if (bytes.length > UNIFIED_APP_MAX_SIZE) {
    return fail(
      "OVERSIZED",
      `固件大小超过 4 MiB 应用分区上限（${formatBytes(bytes.length)}）。`,
      "请确认选择的是应用分区镜像（build/CyberTerm-V*.bin），而不是完整合并镜像。"
    );
  }
  if (bytes.length < 288) {
    return fail("TOO_SMALL", "固件文件过小，不是有效的 ESP32-S3 应用镜像。");
  }

  // Detect merged full-flash image (partition table magic 0xAA 0x50 at 0x8000).
  if (bytes.length >= 0x8020 && bytes[0x8000] === 0xAA && bytes[0x8001] === 0x50) {
    return fail(
      "MERGED_IMAGE",
      "检测到完整合并镜像（包含 0x8000 分区表），已拒绝写入。",
      "V0.1 仅支持 0x10000 独立应用镜像升级，禁止覆盖引导程序与分区表。"
    );
  }

  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const magic = bytes[0];
  if (magic !== ESP_IMAGE_MAGIC) {
    return fail(
      "BAD_MAGIC",
      `文件头标识无效（0x${magic.toString(16).padStart(2, "0")}，预期 0xE9）。`,
      "所选文件不是有效的 ESP32 固件二进制镜像。"
    );
  }

  const segmentCount = bytes[1];
  if (segmentCount < 1 || segmentCount > 16) {
    return fail("BAD_SEGMENTS", `固件段数量异常（${segmentCount}）。`);
  }

  const chipId = view.getUint16(12, true);
  if (chipId !== ESP32S3_CHIP_ID) {
    return fail(
      "WRONG_CHIP",
      `镜像目标芯片不匹配（Chip ID ${chipId}，需要 ESP32-S3 / ID 9）。`,
      "请勿将其它型号芯片的固件写入 ESP32-S3-RLCD-4.2。"
    );
  }

  const hashAppended = bytes[23];
  if (hashAppended !== 0 && hashAppended !== 1) {
    return fail("BAD_HASH_FLAG", "镜像摘要标记字节异常，文件可能已损坏。");
  }

  // Verify ESP-IDF esp_app_desc_t magic at offset 32 (distinguishes app from bootloader).
  const appDescMagic = view.getUint32(32, true);
  if (appDescMagic !== ESP_APP_DESC_MAGIC) {
    return fail(
      "NOT_APP_IMAGE",
      "未在偏移 0x20 检测到 ESP-IDF 应用描述头（可能为引导程序或非应用镜像）。",
      "V0.1 仅支持独立应用分区镜像（0x10000）。"
    );
  }

  // Walk all segments and verify XOR checksum + boundary alignment (+ parse V2.1+ CTFW1 in DROM seg 0).
  let pos = 24;
  let xorSum = 0xEF;
  let ctfw1 = null;
  for (let i = 0; i < segmentCount; i++) {
    if (pos + 8 > bytes.length) {
      return fail("TRUNCATED_SEGMENT", `固件在第 ${i + 1} 段头部处截断。`);
    }
    const loadAddr = view.getUint32(pos, true);
    const segLen = view.getUint32(pos + 4, true);
    pos += 8;
    if (segLen > bytes.length - pos) {
      return fail("TRUNCATED_SEGMENT", `固件第 ${i + 1} 段数据长度超出文件边界。`);
    }
    if (i === 0 && loadAddr >= 0x3C000000 && loadAddr < 0x3E000000) {
      ctfw1 = parseCtfw1Identity(bytes.subarray(pos, pos + segLen), bytes);
    }
    for (let j = 0; j < segLen; j++) {
      xorSum ^= bytes[pos + j];
    }
    pos += segLen;
  }
  if (ctfw1 && ctfw1.malformed) {
    return fail("MALFORMED_CTFW1", "固件内置 CTFW1 板型标识格式异常或重复，已拒绝写入。");
  }

  // Pad to 16-byte boundary with 1-byte XOR checksum at the last byte of the block.
  const checksumPos = ((pos + 16) & ~15) - 1;
  const expectedTotal = checksumPos + 1 + (hashAppended === 1 ? 32 : 0);
  if (expectedTotal !== bytes.length) {
    return fail(
      "SIZE_MISMATCH",
      `镜像结构长度（${expectedTotal} B）与文件实际大小（${bytes.length} B）不一致。`,
      "文件可能不完整、被截断或包含多余尾部数据。"
    );
  }
  if (bytes[checksumPos] !== xorSum) {
    return fail(
      "BAD_XOR_CHECKSUM",
      "镜像段 XOR 校验和不匹配，固件文件可能已损坏。"
    );
  }

  // Verify appended ESP-IDF SHA-256 digest when present.
  if (hashAppended === 1) {
    const bodyHash = await sha256Hex(bytes.subarray(0, bytes.length - 32));
    const storedHash = bytesToHex(bytes.subarray(bytes.length - 32));
    if (bodyHash !== storedHash) {
      return fail(
        "BAD_INTERNAL_SHA256",
        "镜像内置 SHA-256 完整性校验失败，文件已损坏。"
      );
    }
  }

  const fileSha256 = await sha256Hex(bytes);
  const release = KNOWN_RELEASE_IMAGES[fileSha256] || null;

  if (release && release.size !== bytes.length) {
    return fail("ALLOWLIST_SIZE_MISMATCH", "镜像大小与审核记录不一致。");
  }

  const versionForLayout = ctfw1?.version || release?.version || "";
  const requiresUnifiedLayout = isUnifiedVersion(versionForLayout);
  const maxAppSize = requiresUnifiedLayout ? UNIFIED_APP_MAX_SIZE : APP_MAX_SIZE;
  if (bytes.length > maxAppSize) {
    return fail(
      "OVERSIZED",
      `固件大小超过 ${formatBytes(maxAppSize)} 应用分区上限（${formatBytes(bytes.length)}）。`,
      "请确认选择的是匹配目标分区布局的应用镜像。"
    );
  }

  if (!release && !allowUnlisted) {
    const embeddedLabel = ctfw1 ? `${ctfw1.version}-${ctfw1.board}` : null;
    return {
      ok: false,
      code: "UNLISTED_IMAGE",
      reason: embeddedLabel
        ? `检测到固件标识 ${embeddedLabel}，但其 SHA-256 尚未登记在网站已审核正式发布清单中，已保守拒绝写入。`
        : "该固件未在已审核正式镜像清单中，已保守拒绝写入。",
      detail: `本地计算 SHA-256：${fileSha256}。请使用仓库 build/CyberTerm-V*.bin 中已归档并登记的正式镜像；如需烧录本地开发构建，请使用命令行 .\\cyberterm.ps1 FlashDirect。`,
      fileName,
      size: bytes.length,
      sha256: fileSha256,
      ctfw1,
    };
  }

  const padded = padTo4(bytes);
  const localMd5 = md5Hex(padded);

  return {
    ok: true,
    code: "OK",
    fileName,
    size: bytes.length,
    paddedSize: padded.length,
    sha256: fileSha256,
    md5: localMd5,
    chipId,
    segmentCount,
    hashAppended: hashAppended === 1,
    release,
    ctfw1,
    requiresUnifiedLayout,
    maxAppSize,
    versionLabel: release
      ? release.version
      : ctfw1
        ? `${ctfw1.version}-${ctfw1.board} (未登记)`
        : "未登记本地镜像",
  };
}

/**
 * Parse and verify the 3072-byte ESP-IDF partition table read from 0x8000.
 * Supports legacy Mono (3 MiB app0), legacy 4.2C (8 MiB factory), and V2.6+ unified
 * dual-board layout (ct_16m_ota4m_v1: 4 MiB app0 + 4 MiB app1).
 */
export async function validatePartitionTable(bytes, options = {}) {
  const expectedSha256 = options.expectedSha256 || EXPECTED_PARTITION_SHA256;
  const expectedSlotSize = options.expectedSlotSize || APP_MAX_SIZE;
  const boardDisplayName = options.boardDisplayName || "CyberTerm 黑白屏（app3M_fat9M_16MB）";

  if (!(bytes instanceof Uint8Array) || bytes.length !== PARTITION_SIZE) {
    return {
      ok: false,
      code: "PARTITION_READ_SIZE",
      reason: `读取的分区表长度异常（${bytes ? bytes.length : 0} B，预期 ${PARTITION_SIZE} B）。`,
    };
  }

  const actualSha256 = await sha256Hex(bytes);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const entries = [];
  for (let off = 0; off + 32 <= bytes.length; off += 32) {
    const entryMagic = view.getUint16(off, true);
    if (entryMagic === 0xFFFF) break;
    if (entryMagic === 0xEBEB) break; // MD5 footer
    if (entryMagic !== PARTITION_ENTRY_MAGIC) {
      return {
        ok: false,
        code: "PARTITION_CORRUPT",
        reason: "设备分区表格式异常，无法安全识别应用分区。",
        sha256: actualSha256,
      };
    }
    const type = bytes[off + 2];
    const subtype = bytes[off + 3];
    const offset = view.getUint32(off + 4, true);
    const size = view.getUint32(off + 8, true);
    let label = "";
    for (let i = 12; i < 28 && bytes[off + i] !== 0; i++) {
      label += String.fromCharCode(bytes[off + i]);
    }
    entries.push({ type, subtype, offset, size, label });
  }

  if (actualSha256 !== expectedSha256) {
    return {
      ok: false,
      code: "PARTITION_MISMATCH",
      reason: `设备分区表与 ${boardDisplayName} 不匹配，已拒绝写入。`,
      detail: `设备分区表 SHA-256：${actualSha256}`,
      sha256: actualSha256,
      entries,
    };
  }

  const app0 = entries.find((e) => e.type === 0x00 && e.offset === APP_OFFSET);
  if (!app0 || app0.size !== expectedSlotSize || app0.size < APP_MAX_SIZE) {
    return {
      ok: false,
      code: "APP0_MISMATCH",
      reason: `未找到符合 0x10000 / ${formatBytes(expectedSlotSize)} 约束的应用分区。`,
      sha256: actualSha256,
      entries,
    };
  }

  const appEnd = APP_OFFSET + expectedSlotSize;
  const overlap = entries.find(
    (e) => e !== app0 && e.offset < appEnd && e.offset + e.size > APP_OFFSET
  );
  if (overlap) {
    return {
      ok: false,
      code: "PARTITION_OVERLAP",
      reason: `应用写入范围与分区 ${overlap.label} 重叠，已拒绝写入。`,
      sha256: actualSha256,
      entries,
    };
  }

  const nvs = entries.find((e) => e.type === 0x01 && e.subtype === 0x02);
  const layout = actualSha256 === EXPECTED_UNIFIED_PARTITION_SHA256 ? "unified_v26" : "legacy";
  return {
    ok: true,
    code: "OK",
    layout,
    slotSize: app0.size,
    sha256: actualSha256,
    app0,
    nvs: nvs || null,
    entries,
  };
}
