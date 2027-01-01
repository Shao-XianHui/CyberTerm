import test from "node:test";
import assert from "node:assert/strict";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

import {
  APP_MAX_SIZE,
  APP_OFFSET,
  ESP32S3_CHIP_ID,
  ESP_APP_DESC_MAGIC,
  ESP_IMAGE_MAGIC,
  EXPECTED_42C_PARTITION_SHA256,
  EXPECTED_PARTITION_SHA256,
  EXPECTED_UNIFIED_PARTITION_SHA256,
  KNOWN_RELEASE_IMAGES,
  PARTITION_SIZE,
  UNIFIED_APP_MAX_SIZE,
  isUnifiedVersion,
  md5Hex,
  padTo4,
  parseCtfw1Identity,
  sha256Hex,
  validateFirmwareImage,
  validatePartitionTable,
} from "../js/firmware.js";
import { BOARD_PROFILES } from "../js/core/esp32s3-constants.js";
import { FirmwareVerifier } from "../js/core/firmware-verifier.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, "..", "..");
const buildDir = path.join(repoRoot, "build");

/**
 * Build a canonical 3072-byte ESP-IDF binary partition table from entries.
 */
function buildPartitionTable(entries) {
  const buf = new Uint8Array(PARTITION_SIZE);
  buf.fill(0xFF);
  const view = new DataView(buf.buffer);
  let off = 0;
  for (const e of entries) {
    buf[off] = 0xAA;
    buf[off + 1] = 0x50;
    buf[off + 2] = e.type;
    buf[off + 3] = e.subtype;
    view.setUint32(off + 4, e.offset, true);
    view.setUint32(off + 8, e.size, true);
    buf.fill(0x00, off + 12, off + 32);
    for (let i = 0; i < e.label.length && i < 16; i++) {
      buf[off + 12 + i] = e.label.charCodeAt(i);
    }
    view.setUint32(off + 28, e.flags || 0, true);
    off += 32;
  }
  // Standard ESP-IDF MD5 footer (0xEB 0xEB + 14x0xFF + 16-byte MD5 of entries)
  const md5 = crypto.createHash("md5").update(buf.subarray(0, off)).digest();
  buf[off] = 0xEB;
  buf[off + 1] = 0xEB;
  buf.fill(0xFF, off + 2, off + 16);
  buf.set(md5, off + 16);
  return buf;
}

export const CANONICAL_APP3M_FAT9M_ENTRIES = [
  { type: 0x01, subtype: 0x02, offset: 0x9000, size: 0x5000, label: "nvs" },
  { type: 0x01, subtype: 0x00, offset: 0xE000, size: 0x2000, label: "otadata" },
  { type: 0x00, subtype: 0x10, offset: 0x10000, size: 0x300000, label: "app0" },
  { type: 0x00, subtype: 0x11, offset: 0x310000, size: 0x300000, label: "app1" },
  { type: 0x01, subtype: 0x81, offset: 0x610000, size: 0x9E0000, label: "ffat" },
  { type: 0x01, subtype: 0x03, offset: 0xFF0000, size: 0x10000, label: "coredump" },
];

/**
 * Build a syntactically valid minimal ESP32-S3 app image (with valid XOR & SHA-256).
 */
function buildSyntheticAppImage({
  chipId = ESP32S3_CHIP_ID,
  appDescMagic = ESP_APP_DESC_MAGIC,
  payloadSize = 256,
  ctfw1Tag = null,
} = {}) {
  const segLen = payloadSize;
  const bodyEnd = 24 + 8 + segLen;
  const checksumPos = ((bodyEnd + 16) & ~15) - 1;
  const totalNoHash = checksumPos + 1;
  const img = new Uint8Array(totalNoHash + 32);
  const view = new DataView(img.buffer);

  img[0] = ESP_IMAGE_MAGIC;
  img[1] = 1; // 1 segment
  view.setUint16(12, chipId, true);
  img[23] = 1; // hash_appended = 1

  // Segment 0 header at offset 24
  view.setUint32(24, 0x3C020020, true); // load addr (DROM)
  view.setUint32(28, segLen, true);
  // esp_app_desc_t magic at offset 32 (start of segment 0 data)
  view.setUint32(32, appDescMagic, true);

  if (ctfw1Tag) {
    const encoded = new TextEncoder().encode(ctfw1Tag + "\0");
    img.set(encoded, 32 + 128);
  }

  let xorSum = 0xEF;
  for (let i = 0; i < segLen; i++) {
    xorSum ^= img[32 + i];
  }
  img[checksumPos] = xorSum;

  const hash = crypto.createHash("sha256").update(img.subarray(0, totalNoHash)).digest();
  img.set(hash, totalNoHash);
  return img;
}

test("md5Hex matches Node crypto MD5 across empty, ASCII, binary, and large inputs", () => {
  const vectors = [
    new Uint8Array([]),
    new TextEncoder().encode("CyberTerm V0.1"),
    new Uint8Array(1024).map((_, i) => (i * 31) & 0xFF),
    new Uint8Array(65537).map((_, i) => (i * 17 + 5) & 0xFF),
  ];
  for (const v of vectors) {
    const expected = crypto.createHash("md5").update(v).digest("hex");
    assert.equal(md5Hex(v), expected);
  }
});

// The archive can end in a single unpublished pair. Do not infer approval
// from a filename or admit an arbitrary unlisted binary as a candidate.
function stagedPair() {
  const table = fs.readFileSync(path.join(buildDir, "README.md"), "utf8");
  const rows = table.split("<!-- end-releases -->")[0].trimEnd().split(/\r?\n/);
  const staged = rows.filter((line) => line.startsWith("| [") && line.includes(") 候选 "));
  if (!staged.length) return new Map();
  assert.equal(staged.length, 2);
  assert.deepEqual(staged, rows.slice(-2));
  const pair = new Map();
  for (const [i, line] of staged.entries()) {
    const cells = line.split("|").map((c) => c.trim());
    const match = cells[1].match(/^\[(V\d+\.\d+(?:\.\d+)?) (Mono|4\.2C)\]\((CyberTerm-[^)]+\.bin)\) 候选 ([0-9a-f]{40}) ([+-])ping ([+-])scp$/);
    assert.ok(match, cells[1]);
    const [, version, board, name, commit, ping, scp] = match;
    assert.equal(board, ["Mono", "4.2C"][i]);
    assert.equal(name, "CyberTerm-" + version + "-" + board + ".bin");
    const identity = { version, commit, features: { ping: ping === "+", scp: scp === "+" } };
    if (i) assert.deepEqual(identity, pair.values().next().value.identity);
    pair.set(name, { identity, board, size: Number(cells[3].replaceAll(",", "")), hash: cells.at(-2) });
  }
  return pair;
}

test("website accepts formal images and rejects staged candidates by default", async () => {
  const staged = stagedPair();
  const verifier = new FirmwareVerifier();
  const files = fs
    .readdirSync(buildDir)
    .filter((f) => /^CyberTerm-V.*\.bin$/.test(f))
    .sort();
  assert.ok(files.length >= 14, "expected at least 14 historical release images in build/");
  assert.ok(
    Object.keys(KNOWN_RELEASE_IMAGES).length >= files.length - staged.size,
    "allowlist must cover every formal release in build/"
  );

  for (const name of staged.keys()) assert.ok(files.includes(name), name);
  for (const name of files) {
    const raw = new Uint8Array(fs.readFileSync(path.join(buildDir, name)));
    const result = await validateFirmwareImage(raw, name);
    const candidate = staged.get(name);
    if (candidate) {
      assert.equal(result.ok, false);
      assert.equal(result.code, "UNLISTED_IMAGE");
      assert.equal(raw.length, candidate.size);
      assert.equal(result.sha256, candidate.hash);
      assert.equal(crypto.createHash("sha256").update(raw).digest("hex"), candidate.hash);
      assert.equal(result.ctfw1.board, candidate.board);
      assert.equal(result.ctfw1.version, candidate.identity.version);
      assert.equal(result.ctfw1.commit, candidate.identity.commit);
      assert.equal(result.ctfw1.dirty, false);
      assert.deepEqual(result.ctfw1.features, candidate.identity.features);
      // Only the offline verifier is given a test override to exercise layout checks.
      for (const id of ["rlcd42-mono", "rlcd42-tricolor"]) {
        const checked = await verifier.validateLocalImage(raw, name, BOARD_PROFILES[id], { allowUnlisted: true });
        if (id !== result.ctfw1.boardId) {
          assert.equal(checked.code, "BOARD_FIRMWARE_MISMATCH");
          continue;
        }
        assert.equal(checked.ok, true);
        if (isUnifiedVersion(candidate.identity.version)) {
          assert.equal(verifier.verifyFirmwareLayoutCompatibility(checked, { layout: "legacy" }).code, "LAYOUT_MIGRATION_REQUIRED");
          assert.equal(verifier.verifyFirmwareLayoutCompatibility(checked, { layout: "unified_v26" }).ok, true);
        }
      }
      continue;
    }
    assert.equal(result.ok, true, `${name} should pass validation: ${result.reason || ""}`);
    assert.equal(result.chipId, ESP32S3_CHIP_ID);
    if (name.startsWith("CyberTerm-V3.0-")) {
      const board = name.endsWith("-Mono.bin") ? "rlcd42-mono" : "rlcd42-tricolor";
      assert.equal(result.ctfw1.commit, "300c0b79c0dfc1e3c514025674f8b02cb4239ba6");
      assert.equal(result.release.board, board);
      assert.equal(result.release.version, name.slice(10, -4));
      for (const id of ["rlcd42-mono", "rlcd42-tricolor"]) {
        const checked = await verifier.validateLocalImage(raw, name, BOARD_PROFILES[id]);
        if (id !== board) {
          assert.equal(checked.code, "BOARD_FIRMWARE_MISMATCH");
          continue;
        }
        assert.equal(checked.ok, true);
        assert.equal(verifier.verifyFirmwareLayoutCompatibility(checked, { layout: "legacy" }).code, "LAYOUT_MIGRATION_REQUIRED");
        assert.equal(verifier.verifyFirmwareLayoutCompatibility(checked, { layout: "unified_v26" }).ok, true);
      }
    }
    assert.equal(result.size, raw.length);
    const nodeMd5 = crypto.createHash("md5").update(padTo4(raw)).digest("hex");
    assert.equal(result.md5, nodeMd5, `${name} local MD5 must match Node crypto`);
    const nodeSha = crypto.createHash("sha256").update(raw).digest("hex");
    assert.equal(result.sha256, nodeSha, `${name} SHA-256 must match Node crypto`);
  }
});

test("CTFW1 embedded identity parser & dual-board cross-protection distinguish V2.2 Mono vs 4.2C and verify 4.2C 8 MiB factory layout", async () => {
  const commit = "8d8861077e8128a7611bf335ebe88a8bcdba2179";
  const monoV22 = buildSyntheticAppImage({
    payloadSize: 512,
    ctfw1Tag: `CTFW1|V2.2|Mono|${commit}|0|10`,
  });
  const c42V22 = buildSyntheticAppImage({
    payloadSize: 512,
    ctfw1Tag: `CTFW1|V2.2|4.2C|${commit}|0|10`,
  });

  // Unregistered V2.2 binary fails closed by default while still surfacing embedded CTFW1 metadata
  const unlistedMono = await validateFirmwareImage(monoV22, "CyberTerm-V2.2-Mono.bin");
  assert.equal(unlistedMono.ok, false);
  assert.equal(unlistedMono.code, "UNLISTED_IMAGE");
  assert.equal(unlistedMono.ctfw1.version, "V2.2");
  assert.equal(unlistedMono.ctfw1.board, "Mono");
  assert.equal(unlistedMono.ctfw1.boardId, "rlcd42-mono");

  // Bidirectional cross-board guard rejects Mono on 4.2C and 4.2C on Mono
  const verifier = new FirmwareVerifier();
  const monoOnMono = await verifier.validateLocalImage(monoV22, "CyberTerm-V2.2-Mono.bin", BOARD_PROFILES["rlcd42-mono"], {
    allowUnlisted: true,
  });
  assert.equal(monoOnMono.ok, true);
  assert.equal(monoOnMono.ctfw1.board, "Mono");

  const monoOn42C = await verifier.validateLocalImage(monoV22, "CyberTerm-V2.2-Mono.bin", BOARD_PROFILES["rlcd42-tricolor"], {
    allowUnlisted: true,
  });
  assert.equal(monoOn42C.ok, false);
  assert.equal(monoOn42C.code, "BOARD_FIRMWARE_MISMATCH");

  const c42OnMono = await verifier.validateLocalImage(c42V22, "CyberTerm-V2.2-4.2C.bin", BOARD_PROFILES["rlcd42-mono"], {
    allowUnlisted: true,
  });
  assert.equal(c42OnMono.ok, false);
  assert.equal(c42OnMono.code, "BOARD_FIRMWARE_MISMATCH");

  const c42On42C = await verifier.validateLocalImage(c42V22, "CyberTerm-V2.2-4.2C.bin", BOARD_PROFILES["rlcd42-tricolor"], {
    allowUnlisted: true,
  });
  assert.equal(c42On42C.ok, true);
  assert.equal(c42On42C.ctfw1.board, "4.2C");

  // Verify 4.2C independent partition profile does NOT accept Mono partition table
  const monoTable = buildPartitionTable(CANONICAL_APP3M_FAT9M_ENTRIES);
  const monoTableOn42C = await verifier.verifyDevicePartitionTable(monoTable, BOARD_PROFILES["rlcd42-tricolor"]);
  assert.equal(monoTableOn42C.ok, false);
  assert.equal(monoTableOn42C.code, "PARTITION_MISMATCH");
  assert.equal(BOARD_PROFILES["rlcd42-tricolor"].legacy.expectedPartitionSha256, EXPECTED_42C_PARTITION_SHA256);

  // Verify V2.1 dual-board allowlist entries exist
  assert.equal(KNOWN_RELEASE_IMAGES["ccf757ca49f83aae359eb6c4039e1e20717c370dda2f66696f45905ad3df3d4b"].board, "rlcd42-mono");
  assert.equal(KNOWN_RELEASE_IMAGES["9e509d6fd51c7aeafebddcb86507e60ac54ff570adc750cd0c96d5f30b759064"].board, "rlcd42-tricolor");
  assert.equal(parseCtfw1Identity(new Uint8Array(32)), null);
});

test("validateFirmwareImage rejects empty, tiny, oversized, merged, bad magic, wrong chip, bootloader, corrupted, and unlisted images", async () => {
  assert.equal((await validateFirmwareImage(new Uint8Array(0), "empty.bin")).code, "EMPTY_FILE");
  assert.equal((await validateFirmwareImage(new Uint8Array(128), "tiny.bin")).code, "TOO_SMALL");
  assert.equal((await validateFirmwareImage(new Uint8Array(UNIFIED_APP_MAX_SIZE + 1), "huge.bin")).code, "OVERSIZED");

  // Merged full-flash image containing 0xAA 0x50 partition table at 0x8000
  const merged = new Uint8Array(0x12000);
  merged[0] = ESP_IMAGE_MAGIC;
  merged[0x8000] = 0xAA;
  merged[0x8001] = 0x50;
  assert.equal((await validateFirmwareImage(merged, "merged.bin")).code, "MERGED_IMAGE");

  // Bad magic
  const badMagic = buildSyntheticAppImage();
  badMagic[0] = 0x00;
  assert.equal((await validateFirmwareImage(badMagic, "badmagic.bin")).code, "BAD_MAGIC");

  // Wrong chip ID (0 = ESP32 instead of 9 = ESP32-S3)
  const wrongChip = buildSyntheticAppImage({ chipId: 0 });
  assert.equal((await validateFirmwareImage(wrongChip, "esp32.bin")).code, "WRONG_CHIP");

  // Bootloader-like image missing esp_app_desc_t magic at offset 0x20
  const bootloaderLike = buildSyntheticAppImage({ appDescMagic: 0x00000000 });
  assert.equal((await validateFirmwareImage(bootloaderLike, "bootloader.bin")).code, "NOT_APP_IMAGE");

  // Truncated segment
  const validSynthetic = buildSyntheticAppImage();
  assert.equal((await validateFirmwareImage(validSynthetic.subarray(0, 100), "trunc.bin")).code, "TOO_SMALL");
  const badSize = new Uint8Array(validSynthetic.length + 16);
  badSize.set(validSynthetic);
  assert.equal((await validateFirmwareImage(badSize, "extra.bin")).code, "SIZE_MISMATCH");

  // Flipped payload byte -> XOR checksum fails
  const flipped = new Uint8Array(validSynthetic);
  flipped[64] ^= 0xFF;
  assert.equal((await validateFirmwareImage(flipped, "corrupt-xor.bin")).code, "BAD_XOR_CHECKSUM");

  // Flipped internal SHA-256 byte -> internal SHA-256 fails
  const flippedSha = new Uint8Array(validSynthetic);
  flippedSha[flippedSha.length - 1] ^= 0x01;
  assert.equal((await validateFirmwareImage(flippedSha, "corrupt-sha.bin")).code, "BAD_INTERNAL_SHA256");

  // Valid ESP32-S3 app image NOT in conservative V0.1 allowlist
  const unlisted = await validateFirmwareImage(validSynthetic, "dev-local.bin");
  assert.equal(unlisted.ok, false);
  assert.equal(unlisted.code, "UNLISTED_IMAGE");
  assert.ok(unlisted.detail.includes(".\\cyberterm.ps1 FlashDirect"), "detail should include uncorrupted Windows command path");

  // Explicit allowUnlisted option still works for internal test fixtures
  const allowed = await validateFirmwareImage(validSynthetic, "dev-local.bin", { allowUnlisted: true });
  assert.equal(allowed.ok, true);
});

test("validatePartitionTable accepts canonical app3M_fat9M_16MB layout matching EXPECTED_PARTITION_SHA256", async () => {
  const table = buildPartitionTable(CANONICAL_APP3M_FAT9M_ENTRIES);
  const hash = await sha256Hex(table);
  assert.equal(hash, EXPECTED_PARTITION_SHA256, "canonical app3M_fat9M_16MB SHA-256 must match direct-flash.ps1");

  const res = await validatePartitionTable(table);
  assert.equal(res.ok, true);
  assert.equal(res.app0.offset, APP_OFFSET);
  assert.equal(res.app0.size, APP_MAX_SIZE);
  assert.equal(res.nvs.label, "nvs");
});

test("validatePartitionTable rejects wrong size, corrupt entries, and mismatched partition layouts", async () => {
  assert.equal((await validatePartitionTable(new Uint8Array(512))).code, "PARTITION_READ_SIZE");

  const corrupt = new Uint8Array(PARTITION_SIZE);
  corrupt[0] = 0x12;
  corrupt[1] = 0x34;
  assert.equal((await validatePartitionTable(corrupt)).code, "PARTITION_CORRUPT");

  // Different valid partition layout (e.g., 4MB board default)
  const otherBoard = buildPartitionTable([
    { type: 0x01, subtype: 0x02, offset: 0x9000, size: 0x5000, label: "nvs" },
    { type: 0x00, subtype: 0x10, offset: 0x10000, size: 0x140000, label: "app0" },
  ]);
  const res = await validatePartitionTable(otherBoard);
  assert.equal(res.ok, false);
  assert.equal(res.code, "PARTITION_MISMATCH");
});

test("V2.6 unified 4 MiB dual-OTA partition table & strict version-to-layout matching", async () => {
  assert.equal(isUnifiedVersion("V2.5"), false);
  assert.equal(isUnifiedVersion("V2.6"), true);
  assert.equal(isUnifiedVersion("V2.6-dev"), true);
  assert.equal(isUnifiedVersion("V3.0"), true);

  const unifiedEntries = [
    { type: 0x01, subtype: 0x02, offset: 0x9000, size: 0x5000, label: "nvs" },
    { type: 0x01, subtype: 0x00, offset: 0xe000, size: 0x2000, label: "otadata" },
    { type: 0x00, subtype: 0x10, offset: 0x10000, size: 0x400000, label: "app0" },
    { type: 0x00, subtype: 0x11, offset: 0x410000, size: 0x400000, label: "app1" },
    { type: 0x01, subtype: 0x81, offset: 0x810000, size: 0x7e0000, label: "ffat" },
    { type: 0x01, subtype: 0x03, offset: 0xff0000, size: 0x10000, label: "coredump" },
  ];
  const unifiedTable = buildPartitionTable(unifiedEntries);
  assert.equal(await sha256Hex(unifiedTable), EXPECTED_UNIFIED_PARTITION_SHA256);

  const verifier = new FirmwareVerifier();
  for (const boardId of ["rlcd42-mono", "rlcd42-tricolor"]) {
    const check = await verifier.verifyDevicePartitionTable(unifiedTable, BOARD_PROFILES[boardId]);
    assert.equal(check.ok, true, `${boardId} must accept unified V2.6 table`);
    assert.equal(check.layout, "unified_v26");
    assert.equal(check.slotSize, UNIFIED_APP_MAX_SIZE);
  }

  const v26Img = buildSyntheticAppImage({ payloadSize: 512, ctfw1Tag: `CTFW1|V2.6|Mono|${"a".repeat(40)}|0|11` });
  const v25Img = buildSyntheticAppImage({ payloadSize: 512, ctfw1Tag: `CTFW1|V2.5|Mono|${"a".repeat(40)}|0|11` });
  const v26Res = await verifier.validateLocalImage(v26Img, "v26.bin", BOARD_PROFILES["rlcd42-mono"], { allowUnlisted: true });
  const v25Res = await verifier.validateLocalImage(v25Img, "v25.bin", BOARD_PROFILES["rlcd42-mono"], { allowUnlisted: true });
  for (const layout of [undefined, null, "", "unknown", "factory"]) {
    for (const fw of [v26Res, v25Res]) {
      assert.equal(verifier.verifyFirmwareLayoutCompatibility(fw, { layout }).code, "LAYOUT_UNKNOWN");
    }
  }
  assert.equal(verifier.verifyFirmwareLayoutCompatibility({}, { layout: "legacy" }).code, "LAYOUT_UNKNOWN");
  assert.equal(v26Res.requiresUnifiedLayout, true);
  assert.equal(v25Res.requiresUnifiedLayout, false);

  assert.equal(verifier.verifyFirmwareLayoutCompatibility(v26Res, { layout: "unified_v26" }).ok, true);
  assert.equal(verifier.verifyFirmwareLayoutCompatibility(v26Res, { layout: "legacy" }).code, "LAYOUT_MIGRATION_REQUIRED");
  assert.equal(verifier.verifyFirmwareLayoutCompatibility(v25Res, { layout: "legacy" }).ok, true);
  assert.equal(verifier.verifyFirmwareLayoutCompatibility(v25Res, { layout: "unified_v26" }).code, "LAYOUT_DOWNGRADE_BLOCKED");
});
