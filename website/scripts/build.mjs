#!/usr/bin/env node
/**
 * CyberTerm Website Static Builder (Zero External Dependencies).
 *
 * Connected at Build Time. Independent at Runtime:
 *   - Reads canonical bilingual product descriptions from docs/product/DESCRIPTION.{zh-CN,en}.md.
 *   - Renders website/src/templates/page.html into two independent static pages:
 *       website/dist/index.html      (zh-CN, URL: /)
 *       website/dist/en/index.html   (en,    URL: /en/)
 *   - Generates website/js/product-copy.js and copies ONLY the exact 19 whitelisted runtime
 *     assets into website/dist/ (zero Markdown, zero templates, zero tests/docs/research).
 *
 * Usage:
 *   node website/scripts/build.mjs
 */

import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { fileURLToPath } from "node:url";

import {
  generateProductCopyModule,
  loadCanonicalDescriptions,
  PRODUCT_COPY_JS_PATH,
} from "./sync-product-copy.mjs";
import { UI_STRINGS } from "../js/i18n.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
export const WEBSITE_ROOT = path.resolve(__dirname, "..");
export const TEMPLATE_PATH = path.join(WEBSITE_ROOT, "src", "templates", "page.html");
export const DIST_DIR = path.join(WEBSITE_ROOT, "dist");

export const STATIC_COPY_FILES = Object.freeze([
  "favicon.svg",
  "css/site.css",
  "images/hero-hardware.webp",
  "images/dual-editions.webp",
  "images/ssh-session.webp",
  "images/field-usage.webp",
  "js/firmware.js",
  "js/flasher.js",
  "js/product-copy.js",
  "js/i18n.js",
  "js/main.js",
  "js/core/esp32s3-constants.js",
  "js/core/device-manager.js",
  "js/core/serial-session-manager.js",
  "js/core/bootloader-manager.js",
  "js/core/flash-engine.js",
  "js/core/reset-manager.js",
  "js/core/firmware-verifier.js",
  "js/core/orchestrator.js",
  "vendor/esptool-js/bundle.js",
  "vendor/esptool-js/LICENSE",
]);

export const BUILD_WHITELIST = Object.freeze([
  "index.html",
  "en/index.html",
  ...STATIC_COPY_FILES,
]);

function escapeHtml(text) {
  return String(text)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

function sha256Buffer(buf) {
  return crypto.createHash("sha256").update(buf).digest("hex");
}

export function renderPageFromTemplate(templateHtml, { lang, product, ui }) {
  const isEn = lang === "en";
  const tokens = {
    HTML_LANG: lang,
    PAGE_TITLE: escapeHtml(ui.pageTitle),
    META_DESCRIPTION: escapeHtml(`${product.tagline} ${product.summary}`),
    CANONICAL_URL: isEn ? "https://vimer.top/en/" : "https://vimer.top/",
    ASSET_PREFIX: isEn ? "../" : "",
    ZH_HREF: isEn ? "../" : "./",
    EN_HREF: isEn ? "./" : "en/",
    ZH_CURRENT_ATTR: isEn ? "" : ' aria-current="page"',
    EN_CURRENT_ATTR: isEn ? ' aria-current="page"' : "",
    HERO_TITLE: escapeHtml(product.title),
    HERO_TAGLINE: escapeHtml(product.tagline),
    HERO_SUMMARY: escapeHtml(product.summary),
    FACTS_ARIA_LABEL: escapeHtml(ui.factsAriaLabel),
    HERO_CAP_0: escapeHtml(product.capabilities[0]),
    HERO_CAP_1: escapeHtml(product.capabilities[1]),
    HERO_CAP_2: escapeHtml(product.capabilities[2]),
    HERO_MANIFESTO: escapeHtml(product.manifesto),
  };

  for (const [k, v] of Object.entries(ui)) {
    tokens[`UI_${k}`] = escapeHtml(v);
  }

  let html = templateHtml.replace(/\r\n/g, "\n");
  for (const [key, value] of Object.entries(tokens)) {
    html = html.split(`{{${key}}}`).join(value);
  }

  const leftover = html.match(/\{\{[A-Za-z0-9_]+\}\}/g);
  if (leftover && leftover.length > 0) {
    throw new Error(`Unresolved template placeholders for ${lang}: ${[...new Set(leftover)].join(", ")}`);
  }
  return html;
}

export function buildWebsite({ distDir = DIST_DIR, syncProductCopyModule = true } = {}) {
  if (!fs.existsSync(TEMPLATE_PATH)) {
    throw new Error(`Missing HTML template: ${TEMPLATE_PATH}`);
  }
  const canonical = loadCanonicalDescriptions();
  const templateHtml = fs.readFileSync(TEMPLATE_PATH, "utf8");

  // Keep website/js/product-copy.js synchronized with docs/product/
  const productCopySource = generateProductCopyModule(canonical);
  if (syncProductCopyModule) {
    fs.writeFileSync(PRODUCT_COPY_JS_PATH, productCopySource, "utf8");
  }

  // Clean and recreate independent static release directory cleanly (retry on Windows transient locks)
  fs.rmSync(distDir, { recursive: true, force: true, maxRetries: 5, retryDelay: 50 });
  fs.mkdirSync(path.join(distDir, "en"), { recursive: true });

  // Render zh-CN (/) and en (/en/) from the single template
  const zhHtml = renderPageFromTemplate(templateHtml, {
    lang: "zh-CN",
    product: canonical["zh-CN"],
    ui: UI_STRINGS["zh-CN"],
  });
  const enHtml = renderPageFromTemplate(templateHtml, {
    lang: "en",
    product: canonical.en,
    ui: UI_STRINGS.en,
  });

  fs.writeFileSync(path.join(distDir, "index.html"), zhHtml, "utf8");
  fs.writeFileSync(path.join(distDir, "en", "index.html"), enHtml, "utf8");

  // Copy exact static runtime assets verbatim (preserving exact LF bytes of vendor/esptool-js/*)
  for (const rel of STATIC_COPY_FILES) {
    const src = path.join(WEBSITE_ROOT, rel);
    const dst = path.join(distDir, rel);
    if (!fs.existsSync(src)) {
      throw new Error(`Missing required runtime asset: ${src}`);
    }
    fs.mkdirSync(path.dirname(dst), { recursive: true });
    fs.copyFileSync(src, dst);
  }

  // Compute complete build manifest (19 files)
  const manifest = {};
  let totalBytes = 0;
  for (const rel of BUILD_WHITELIST) {
    const abs = path.join(distDir, rel);
    if (!fs.existsSync(abs) || !fs.statSync(abs).isFile()) {
      throw new Error(`Build output missing whitelisted file: ${rel}`);
    }
    const buf = fs.readFileSync(abs);
    totalBytes += buf.length;
    manifest[rel] = { size: buf.length, sha256: sha256Buffer(buf) };
  }

  return {
    distDir,
    fileCount: BUILD_WHITELIST.length,
    totalBytes,
    manifest,
  };
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(fileURLToPath(import.meta.url))) {
  const result = buildWebsite();
  console.log(
    `[build] Built static site into ${result.distDir} (${result.fileCount} files, ${result.totalBytes} B)`
  );
}
