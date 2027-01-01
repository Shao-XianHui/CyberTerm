import test from "node:test";
import assert from "node:assert/strict";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { DIST_DIR, buildWebsite } from "../scripts/build.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const websiteDir = path.resolve(__dirname, "..");

// Ensure built artifacts exist without mutating dist/ concurrently across parallel test workers
if (!fs.existsSync(path.join(DIST_DIR, "index.html")) || !fs.existsSync(path.join(DIST_DIR, "en", "index.html"))) {
  buildWebsite();
}

function readDistUtf8(relPath) {
  return fs.readFileSync(path.join(DIST_DIR, relPath), "utf8");
}

function listBuiltRuntimeJsFiles() {
  const coreDir = path.join(DIST_DIR, "js", "core");
  const coreFiles = fs.existsSync(coreDir)
    ? fs.readdirSync(coreDir).filter((f) => f.endsWith(".js")).map((f) => `js/core/${f}`)
    : [];
  return ["js/firmware.js", "js/flasher.js", "js/product-copy.js", "js/i18n.js", "js/main.js", ...coreFiles];
}

test("Built dist/ HTML/CSS/JS contain zero external CDN, font, script, or upload requests (W03)", () => {
  const htmlFiles = ["index.html", "en/index.html"];
  const css = readDistUtf8("css/site.css");
  const jsFiles = listBuiltRuntimeJsFiles();

  assert.doesNotMatch(css, /https?:\/\//i);

  const releaseLinks = [
    "https://github.com/Shao-XianHui/CyberTerm/raw/V3.0/build/CyberTerm-V3.0-Mono.bin",
    "https://github.com/Shao-XianHui/CyberTerm/raw/V3.0/build/CyberTerm-V3.0-4.2C.bin",
    "https://github.com/Shao-XianHui/CyberTerm/blob/V3.0/build/README.md",
  ];
  const allowedHtmlUrls = new Set([
    ...releaseLinks,
    "https://github.com/Shao-XianHui/CyberTerm",
    "https://vimer.top/",
    "https://vimer.top/en/",
  ]);

  for (const h of htmlFiles) {
    const html = readDistUtf8(h);
    for (const link of releaseLinks) {
      assert.ok(html.includes(`href="${link}"`), `${h} missing release link ${link}`);
    }
    // Block any external script, stylesheet, icon, img, or iframe (canonical/alternate SEO links are metadata only)
    assert.doesNotMatch(html, /<(script|img|iframe)[^>]+src\s*=\s*["']https?:/i, `${h} has external media/script`);
    assert.doesNotMatch(html, /<link[^>]+rel\s*=\s*["'](stylesheet|icon|preload|preconnect)["'][^>]+href\s*=\s*["']https?:/i, `${h} has external stylesheet/icon`);
    const urls = html.match(/https?:\/\/[^\s"'<>]+/g) || [];
    for (const url of urls) {
      assert.ok(allowedHtmlUrls.has(url), `${h} contains unexpected external URL: ${url}`);
    }
  }

  for (const f of jsFiles) {
    const src = readDistUtf8(f);
    assert.doesNotMatch(src, /https?:\/\//i, `${f} must not contain external URLs`);
    assert.doesNotMatch(src, /\bfetch\s*\(/, `${f} must not make network fetch requests`);
    assert.doesNotMatch(src, /\bXMLHttpRequest\b/, `${f} must not use XHR`);
    assert.doesNotMatch(src, /\binnerHTML\b/, `${f} must use textContent instead of raw HTML injection`);
  }
});

test("Built dist/ pages do not statically load esptool-js bundle (W10)", () => {
  const mainJs = readDistUtf8("js/main.js");
  const flashEngineJs = readDistUtf8("js/core/flash-engine.js");
  const jsFiles = listBuiltRuntimeJsFiles();

  for (const h of ["index.html", "en/index.html"]) {
    assert.doesNotMatch(readDistUtf8(h), /<(script|link)[^>]*esptool-js/i);
  }
  assert.doesNotMatch(mainJs, /esptool-js/i);
  for (const f of jsFiles) {
    const src = readDistUtf8(f);
    assert.doesNotMatch(src, /^\s*import\s+.*esptool-js/m, `${f} must not statically import esptool-js`);
  }
  assert.match(flashEngineJs, /import\(\s*["']\.\.\/\.\.\/vendor\/esptool-js\/bundle\.js["']\s*\)/);
});

test("vendored esptool-js bundle and LICENSE (source & built dist/) match SHA-256 recorded in vendor/MANIFEST.md (W03)", () => {
  const manifest = fs.readFileSync(path.join(websiteDir, "vendor/MANIFEST.md"), "utf8");
  for (const baseDir of [websiteDir, DIST_DIR]) {
    const bundleBytes = fs.readFileSync(path.join(baseDir, "vendor/esptool-js/bundle.js"));
    const licenseBytes = fs.readFileSync(path.join(baseDir, "vendor/esptool-js/LICENSE"));
    const bundleSha = crypto.createHash("sha256").update(bundleBytes).digest("hex");
    const licenseSha = crypto.createHash("sha256").update(licenseBytes).digest("hex");

    assert.ok(manifest.includes(bundleSha), `MANIFEST.md must record exact bundle.js SHA-256 (${bundleSha})`);
    assert.ok(manifest.includes(licenseSha), `MANIFEST.md must record exact LICENSE SHA-256 (${licenseSha})`);
  }
});

test("Built dist/index.html and dist/en/index.html include localized noscript fallback, same-origin favicon, and accessible live status region (W02)", () => {
  const zhHtml = readDistUtf8("index.html");
  const enHtml = readDistUtf8("en/index.html");

  for (const [label, html, iconHref] of [
    ["dist/index.html", zhHtml, "favicon.svg"],
    ["dist/en/index.html", enHtml, "../favicon.svg"],
  ]) {
    assert.match(html, /<noscript>[\s\S]*<\/noscript>/, `${label} missing noscript`);
    assert.match(html, /aria-live=["']polite["']/, `${label} missing aria-live`);
    assert.match(html, /<details[^>]*>/, `${label} missing native details`);
    assert.ok(html.includes(`href="${iconHref}"`), `${label} missing same-origin icon ${iconHref}`);
  }
  assert.ok(fs.existsSync(path.join(DIST_DIR, "favicon.svg")), "dist/favicon.svg must exist");
  assert.ok(zhHtml.includes('<link rel="canonical" href="https://vimer.top/">'));
  assert.ok(enHtml.includes('<link rel="canonical" href="https://vimer.top/en/">'));
  assert.ok(zhHtml.includes('hreflang="en" href="https://vimer.top/en/"'));
  assert.ok(enHtml.includes('hreflang="zh-CN" href="https://vimer.top/"'));
});
