import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

import {
  CANONICAL_FILES,
  checkConsistency,
  loadCanonicalDescriptions,
} from "../scripts/sync-product-copy.mjs";
import { BUILD_WHITELIST, DIST_DIR, buildWebsite } from "../scripts/build.mjs";
import { PRODUCT_COPY } from "../js/product-copy.js";
import { UI_STRINGS, normalizeLang, resolveInitialLang } from "../js/i18n.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, "..", "..");

test("canonical product descriptions exist in docs/product/ with exact 4-part ZH/EN structural parity", () => {
  assert.ok(fs.existsSync(path.join(repoRoot, "docs", "product", "README.md")));
  assert.ok(fs.existsSync(CANONICAL_FILES["zh-CN"]));
  assert.ok(fs.existsSync(CANONICAL_FILES.en));

  const canonical = loadCanonicalDescriptions();
  assert.equal(canonical["zh-CN"].title, "CyberTerm");
  assert.equal(canonical.en.title, "CyberTerm");
  assert.equal(canonical["zh-CN"].capabilities.length, 3);
  assert.equal(canonical.en.capabilities.length, 3);
  assert.ok(canonical["zh-CN"].manifesto.includes("向计算机发展史致敬"));
  assert.ok(canonical["zh-CN"].manifesto.includes("不是为了成为生产力工具"));
  assert.ok(canonical.en.manifesto.includes("tribute to the history of computing"));
  assert.ok(canonical.en.manifesto.includes("not built to be a productivity tool"));

  // Guardrail: never claim unimplemented touch operation in canonical product copy
  assert.doesNotMatch(canonical["zh-CN"].rawMarkdown, /触控操作|触摸交互|支持触控/);
  assert.doesNotMatch(canonical.en.rawMarkdown, /\btouchscreen\b|\btouch input\b|\btouch support\b/i);
});

test("build pipeline deterministically generates dist/index.html (zh-CN) & dist/en/index.html (en) matching docs/product/ and READMEs", () => {
  const tmpBase = fs.mkdtempSync(path.join(os.tmpdir(), "cyberterm-build-det-"));
  try {
    const d1 = path.join(tmpBase, "dist1");
    const d2 = path.join(tmpBase, "dist2");
    const build1 = buildWebsite({ distDir: d1, syncProductCopyModule: false });
    const build2 = buildWebsite({ distDir: d2, syncProductCopyModule: false });
    assert.equal(build1.fileCount, BUILD_WHITELIST.length);
    assert.deepEqual(build1.manifest, build2.manifest, "repeated builds must be byte-for-byte deterministic");

    // Built dist must contain ONLY the exact whitelisted static release files (zero templates/markdown)
    assert.equal(fs.existsSync(path.join(d1, "index.html")), true);
    assert.equal(fs.existsSync(path.join(d1, "en", "index.html")), true);
    assert.equal(fs.existsSync(path.join(d1, "src")), false);
    assert.equal(fs.existsSync(path.join(d1, "scripts")), false);
    assert.equal(fs.existsSync(path.join(d1, "docs")), false);
  } finally {
    fs.rmSync(tmpBase, { recursive: true, force: true });
  }

  // Ensure shared website/dist/ exists and matches docs/product/ & READMEs character-for-character
  if (!fs.existsSync(path.join(DIST_DIR, "index.html")) || !fs.existsSync(path.join(DIST_DIR, "en", "index.html"))) {
    buildWebsite();
  }
  const result = checkConsistency({ checkDist: true });
  assert.equal(result.ok, true, `Product copy drift detected:\n - ${result.errors.join("\n - ")}`);

  const canonical = result.canonical;
  for (const lang of ["zh-CN", "en"]) {
    assert.deepEqual(PRODUCT_COPY[lang], {
      title: canonical[lang].title,
      tagline: canonical[lang].tagline,
      summary: canonical[lang].summary,
      capabilities: canonical[lang].capabilities,
      manifesto: canonical[lang].manifesto,
    });
  }
});

test("website/js/i18n.js resolves URL path, query, docLang, and storage cleanly with symmetric ZH/EN keys", () => {
  assert.equal(normalizeLang("en-US"), "en");
  assert.equal(normalizeLang("zh-CN"), "zh-CN");
  assert.equal(normalizeLang(""), "zh-CN");

  const mem = new Map();
  const fakeStore = { getItem: (k) => mem.get(k) ?? null, setItem: (k, v) => mem.set(k, v) };
  assert.equal(resolveInitialLang({ pathname: "/", search: "" }, fakeStore, "zh-CN"), "zh-CN");
  assert.equal(resolveInitialLang({ pathname: "/en/", search: "" }, fakeStore, "en"), "en");
  assert.equal(resolveInitialLang({ pathname: "/", search: "?lang=en" }, fakeStore, "zh-CN"), "en");
  assert.equal(resolveInitialLang({ pathname: "/en/", search: "?lang=zh-CN" }, fakeStore, "en"), "zh-CN");

  const zhKeys = Object.keys(UI_STRINGS["zh-CN"]).sort();
  const enKeys = Object.keys(UI_STRINGS.en).sort();
  assert.deepEqual(enKeys, zhKeys, "UI_STRINGS zh-CN and en must maintain identical keys");
});
