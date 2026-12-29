#!/usr/bin/env node
/**
 * CyberTerm Canonical Product Description Sync & Consistency Checker.
 *
 * Single Source of Truth:
 *   docs/product/DESCRIPTION.zh-CN.md
 *   docs/product/DESCRIPTION.en.md
 *
 * Downstream synchronized targets:
 *   - README.zh-CN.md               (between <!-- product-description:zh-CN:start/end -->)
 *   - README.md                     (between <!-- product-description:en:start/end -->)
 *   - website/js/product-copy.js    (generated pure ES Module consumed by website/js/main.js)
 *   - website/dist/index.html       (built zh-CN static page from website/src/templates/page.html)
 *   - website/dist/en/index.html    (built en static page from website/src/templates/page.html)
 *
 * Usage:
 *   node website/scripts/sync-product-copy.mjs --check   (read-only verification, exits non-zero on drift)
 *   node website/scripts/sync-product-copy.mjs --write   (sync READMEs and website/js/product-copy.js)
 */

import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
export const WEBSITE_ROOT = path.resolve(__dirname, "..");
export const REPO_ROOT = path.resolve(WEBSITE_ROOT, "..");

export const CANONICAL_FILES = Object.freeze({
  "zh-CN": path.join(REPO_ROOT, "docs", "product", "DESCRIPTION.zh-CN.md"),
  en: path.join(REPO_ROOT, "docs", "product", "DESCRIPTION.en.md"),
});

export const PRODUCT_COPY_JS_PATH = path.join(WEBSITE_ROOT, "js", "product-copy.js");
export const DIST_INDEX_ZH_PATH = path.join(WEBSITE_ROOT, "dist", "index.html");
export const DIST_INDEX_EN_PATH = path.join(WEBSITE_ROOT, "dist", "en", "index.html");
export const ROOT_README_ZH_PATH = path.join(REPO_ROOT, "README.zh-CN.md");
export const ROOT_README_EN_PATH = path.join(REPO_ROOT, "README.md");

function normalizeLf(str) {
  return String(str).replace(/\r\n/g, "\n").trim();
}

export function parseCanonicalDescription(markdown, langLabel = "") {
  const normalized = normalizeLf(markdown);
  const blocks = normalized.split(/\n{2,}/).map((b) => b.trim()).filter(Boolean);
  if (blocks.length !== 5) {
    throw new Error(
      `[${langLabel}] Expected 5 markdown blocks (title, tagline, summary, 3-item bullet list, manifesto), got ${blocks.length}`
    );
  }

  const [titleBlock, taglineBlock, summaryBlock, bulletsBlock, manifestoBlock] = blocks;
  if (!titleBlock.startsWith("# ")) {
    throw new Error(`[${langLabel}] Block 1 must be H1 title starting with '# '`);
  }
  const title = titleBlock.slice(2).trim();

  if (!taglineBlock.startsWith("**") || !taglineBlock.endsWith("**") || taglineBlock.includes("\n")) {
    throw new Error(`[${langLabel}] Block 2 must be a single bold positioning line (**...**)`);
  }
  const tagline = taglineBlock.slice(2, -2).trim();

  if (summaryBlock.startsWith("-") || summaryBlock.startsWith("#") || summaryBlock.includes("\n")) {
    throw new Error(`[${langLabel}] Block 3 must be a single product definition paragraph`);
  }
  const summary = summaryBlock;

  const bulletLines = bulletsBlock.split("\n");
  if (bulletLines.length !== 3 || !bulletLines.every((l) => l.startsWith("- "))) {
    throw new Error(`[${langLabel}] Block 4 must contain exactly 3 capability bullets starting with '- '`);
  }
  const capabilities = bulletLines.map((l) => l.slice(2).trim());

  if (manifestoBlock.startsWith("-") || manifestoBlock.startsWith("#") || manifestoBlock.includes("\n")) {
    throw new Error(`[${langLabel}] Block 5 must be a single tribute/philosophy paragraph`);
  }
  const manifesto = manifestoBlock;

  return {
    rawMarkdown: normalized,
    title,
    tagline,
    summary,
    capabilities,
    manifesto,
  };
}

export function loadCanonicalDescriptions() {
  const result = {};
  for (const [lang, filePath] of Object.entries(CANONICAL_FILES)) {
    if (!fs.existsSync(filePath)) {
      throw new Error(`Missing canonical product description file: ${filePath}`);
    }
    const md = fs.readFileSync(filePath, "utf8");
    result[lang] = parseCanonicalDescription(md, lang);
  }
  if (result["zh-CN"].title !== result.en.title) {
    throw new Error("Title mismatch between zh-CN and en canonical descriptions");
  }
  if (result["zh-CN"].capabilities.length !== result.en.capabilities.length) {
    throw new Error("Capability count mismatch between zh-CN and en canonical descriptions");
  }
  return result;
}

export function generateProductCopyModule(canonical) {
  const payload = {
    "zh-CN": {
      title: canonical["zh-CN"].title,
      tagline: canonical["zh-CN"].tagline,
      summary: canonical["zh-CN"].summary,
      capabilities: canonical["zh-CN"].capabilities,
      manifesto: canonical["zh-CN"].manifesto,
    },
    en: {
      title: canonical.en.title,
      tagline: canonical.en.tagline,
      summary: canonical.en.summary,
      capabilities: canonical.en.capabilities,
      manifesto: canonical.en.manifesto,
    },
  };
  return (
    `/**\n` +
    ` * AUTO-GENERATED from docs/product/DESCRIPTION.zh-CN.md and docs/product/DESCRIPTION.en.md.\n` +
    ` * Do NOT edit product copy here directly; update docs/product/ and run:\n` +
    ` *   cd website && npm run build\n` +
    ` */\n\n` +
    `export const PRODUCT_COPY = Object.freeze(${JSON.stringify(payload, null, 2)});\n`
  );
}

function escapeHtml(text) {
  return String(text)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function extractMarkedRegion(content, startMarker, endMarker, label) {
  const norm = content.replace(/\r\n/g, "\n");
  const startIdx = norm.indexOf(startMarker);
  const endIdx = norm.indexOf(endMarker);
  if (startIdx < 0 || endIdx < 0 || endIdx <= startIdx) {
    throw new Error(`Missing sync markers (${startMarker} ... ${endMarker}) in ${label}`);
  }
  const inner = norm.slice(startIdx + startMarker.length, endIdx).trim();
  return { norm, startIdx, endIdx, inner };
}

function replaceMarkedRegion(content, startMarker, endMarker, replacement, label) {
  const eol = content.includes("\r\n") ? "\r\n" : "\n";
  const { norm, startIdx, endIdx } = extractMarkedRegion(content, startMarker, endMarker, label);
  const updated =
    norm.slice(0, startIdx + startMarker.length) +
    "\n" +
    replacement.replace(/\r\n/g, "\n") +
    "\n" +
    norm.slice(endIdx);
  return eol === "\r\n" ? updated.replace(/\n/g, "\r\n") : updated;
}

function verifyBuiltHtmlMatchesCanonical(htmlPath, lang, product, errors) {
  if (!fs.existsSync(htmlPath)) {
    errors.push(`Missing built HTML artifact: ${htmlPath} (run: cd website && npm run build)`);
    return;
  }
  const html = fs.readFileSync(htmlPath, "utf8");
  if (/\{\{[A-Za-z0-9_]+\}\}/.test(html)) {
    errors.push(`Unresolved template placeholder found in ${htmlPath}`);
  }
  const expectedSnippets = [
    `<html lang="${lang}">`,
    `<span id="hero-title-text">${escapeHtml(product.title)}</span>`,
    `<p id="hero-lead" class="hero-lead">${escapeHtml(product.tagline)}</p>`,
    `<p id="hero-desc" class="hero-desc">${escapeHtml(product.summary)}</p>`,
    `<li id="hero-cap-0">${escapeHtml(product.capabilities[0])}</li>`,
    `<li id="hero-cap-1">${escapeHtml(product.capabilities[1])}</li>`,
    `<li id="hero-cap-2">${escapeHtml(product.capabilities[2])}</li>`,
    `<p id="hero-manifesto" class="hero-manifesto">${escapeHtml(product.manifesto)}</p>`,
  ];
  for (const snippet of expectedSnippets) {
    if (!html.includes(snippet)) {
      errors.push(`${path.relative(REPO_ROOT, htmlPath)} does not match canonical ${lang} snippet: ${snippet.slice(0, 60)}...`);
    }
  }
}

export function checkConsistency({ checkDist = true } = {}) {
  const canonical = loadCanonicalDescriptions();
  const errors = [];

  // 1. Check docs/product/README.md exists
  const docReadme = path.join(REPO_ROOT, "docs", "product", "README.md");
  if (!fs.existsSync(docReadme)) {
    errors.push("Missing docs/product/README.md");
  }

  // 2. Check website/js/product-copy.js matches generated output
  const expectedJs = generateProductCopyModule(canonical);
  if (!fs.existsSync(PRODUCT_COPY_JS_PATH)) {
    errors.push("Missing website/js/product-copy.js (run: npm run build)");
  } else {
    const actualJs = fs.readFileSync(PRODUCT_COPY_JS_PATH, "utf8").replace(/\r\n/g, "\n");
    if (actualJs !== expectedJs) {
      errors.push("website/js/product-copy.js is out of sync with docs/product/DESCRIPTION.{zh-CN,en}.md");
    }
  }

  // 3. Check README.zh-CN.md starts with canonical Chinese product description
  if (!fs.existsSync(ROOT_README_ZH_PATH)) {
    errors.push("Missing root README.zh-CN.md");
  } else {
    try {
      const { inner, norm, startIdx } = extractMarkedRegion(
        fs.readFileSync(ROOT_README_ZH_PATH, "utf8"),
        "<!-- product-description:zh-CN:start -->",
        "<!-- product-description:zh-CN:end -->",
        "README.zh-CN.md"
      );
      if (norm.slice(0, startIdx).trim().length > 0) {
        errors.push("README.zh-CN.md must begin directly with the canonical product description block");
      }
      if (inner !== canonical["zh-CN"].rawMarkdown) {
        errors.push("README.zh-CN.md product description does not match docs/product/DESCRIPTION.zh-CN.md");
      }
    } catch (e) {
      errors.push(e.message);
    }
  }

  // 4. Check README.md starts with canonical English product description
  if (!fs.existsSync(ROOT_README_EN_PATH)) {
    errors.push("Missing root README.md");
  } else {
    try {
      const { inner, norm, startIdx } = extractMarkedRegion(
        fs.readFileSync(ROOT_README_EN_PATH, "utf8"),
        "<!-- product-description:en:start -->",
        "<!-- product-description:en:end -->",
        "README.md"
      );
      if (norm.slice(0, startIdx).trim().length > 0) {
        errors.push("README.md must begin directly with the canonical product description block");
      }
      if (inner !== canonical.en.rawMarkdown) {
        errors.push("README.md product description does not match docs/product/DESCRIPTION.en.md");
      }
    } catch (e) {
      errors.push(e.message);
    }
  }

  // 5. Check built static HTML artifacts (dist/index.html & dist/en/index.html)
  if (checkDist) {
    verifyBuiltHtmlMatchesCanonical(DIST_INDEX_ZH_PATH, "zh-CN", canonical["zh-CN"], errors);
    verifyBuiltHtmlMatchesCanonical(DIST_INDEX_EN_PATH, "en", canonical.en, errors);
  }

  // 6. Ensure no stale hand-maintained website/index.html duplicates product copy outside src/templates/ & dist/
  if (fs.existsSync(path.join(WEBSITE_ROOT, "index.html"))) {
    errors.push("Legacy website/index.html exists; HTML pages must be built from website/src/templates/page.html into website/dist/");
  }

  return { ok: errors.length === 0, errors, canonical };
}

export function syncAll() {
  const canonical = loadCanonicalDescriptions();

  // 1. Write website/js/product-copy.js
  fs.writeFileSync(PRODUCT_COPY_JS_PATH, generateProductCopyModule(canonical), "utf8");

  // 2. Sync README.zh-CN.md
  if (fs.existsSync(ROOT_README_ZH_PATH)) {
    const updated = replaceMarkedRegion(
      fs.readFileSync(ROOT_README_ZH_PATH, "utf8"),
      "<!-- product-description:zh-CN:start -->",
      "<!-- product-description:zh-CN:end -->",
      canonical["zh-CN"].rawMarkdown,
      "README.zh-CN.md"
    );
    fs.writeFileSync(ROOT_README_ZH_PATH, updated, "utf8");
  }

  // 3. Sync README.md
  if (fs.existsSync(ROOT_README_EN_PATH)) {
    const updated = replaceMarkedRegion(
      fs.readFileSync(ROOT_README_EN_PATH, "utf8"),
      "<!-- product-description:en:start -->",
      "<!-- product-description:en:end -->",
      canonical.en.rawMarkdown,
      "README.md"
    );
    fs.writeFileSync(ROOT_README_EN_PATH, updated, "utf8");
  }

  return canonical;
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(fileURLToPath(import.meta.url))) {
  const mode = process.argv.includes("--write") ? "write" : "check";
  if (mode === "write") {
    syncAll();
    const res = checkConsistency({ checkDist: false });
    if (!res.ok) {
      console.error("[sync-product-copy] Sync completed with errors:\n - " + res.errors.join("\n - "));
      process.exit(1);
    }
    console.log("[sync-product-copy] Synchronized product-copy.js, README.md, and README.zh-CN.md. Run `npm run build` to build website/dist/.");
  } else {
    const res = checkConsistency({ checkDist: true });
    if (!res.ok) {
      console.error("[sync-product-copy] Consistency check FAILED:\n - " + res.errors.join("\n - "));
      process.exit(1);
    }
    console.log("[sync-product-copy] PASS: All canonical product descriptions, READMEs, and built dist/ pages are in sync.");
  }
}
