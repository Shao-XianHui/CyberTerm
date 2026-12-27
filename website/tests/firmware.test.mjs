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
  EXPECTED_PARTITION_SHA256,
  KNOWN_RELEASE_IMAGES,
  PARTITION_SIZE,
  md5Hex,
  padTo4,
  sha256Hex,
  validateFirmwareImage,
  validatePartitionTable,
} from "../js/firmware.js";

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
function buildSyntheticAppImage({ chipId = ESP32S3_CHIP_ID, appDescMagic = ESP_APP_DESC_MAGIC, payloadSize = 256 } = {}) {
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
  view.setUint32(24, 0x3C020020, true); // load addr
  view.setUint32(28, segLen, true);
  // esp_app_desc_t magic at offset 32 (start of segment 0 data)
  view.setUint32(32, appDescMagic, true);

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

test("validateFirmwareImage accepts all 14 reviewed CyberTerm monochrome release images in build/", async () => {
  const files = fs
    .readdirSync(buildDir)
    .filter((f) => /^CyberTerm-V.*\.bin$/.test(f))
    .sort();
  assert.equal(files.length, Object.keys(KNOWN_RELEASE_IMAGES).length, "release count should match allowlist");

  for (const name of files) {
    const raw = new Uint8Array(fs.readFileSync(path.join(buildDir, name)));
    const result = await validateFirmwareImage(raw, name);
    assert.equal(result.ok, true, `${name} should pass validation: ${result.reason || ""}`);
    assert.equal(result.chipId, ESP32S3_CHIP_ID);
    assert.equal(result.size, raw.length);
    const nodeMd5 = crypto.createHash("md5").update(padTo4(raw)).digest("hex");
    assert.equal(result.md5, nodeMd5, `${name} local MD5 must match Node crypto`);
    const nodeSha = crypto.createHash("sha256").update(raw).digest("hex");
    assert.equal(result.sha256, nodeSha, `${name} SHA-256 must match Node crypto`);
  }
});

test("validateFirmwareImage rejects empty, tiny, oversized, merged, bad magic, wrong chip, bootloader, corrupted, and unlisted images", async () => {
  assert.equal((await validateFirmwareImage(new Uint8Array(0), "empty.bin")).code, "EMPTY_FILE");
  assert.equal((await validateFirmwareImage(new Uint8Array(128), "tiny.bin")).code, "TOO_SMALL");
  assert.equal((await validateFirmwareImage(new Uint8Array(APP_MAX_SIZE + 1), "huge.bin")).code, "OVERSIZED");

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
