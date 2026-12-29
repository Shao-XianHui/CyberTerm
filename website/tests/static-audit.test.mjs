import test from "node:test";
import assert from "node:assert/strict";
import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const websiteDir = path.resolve(__dirname, "..");

function readUtf8(relPath) {
  return fs.readFileSync(path.join(websiteDir, relPath), "utf8");
}

function listRuntimeJsFiles() {
  const coreDir = path.join(websiteDir, "js", "core");
  const coreFiles = fs.existsSync(coreDir)
    ? fs.readdirSync(coreDir).filter((f) => f.endsWith(".js")).map((f) => `js/core/${f}`)
    : [];
  return ["js/firmware.js", "js/flasher.js", "js/main.js", ...coreFiles];
}

test("HTML/CSS/JS contain zero external CDN, font, script, or upload requests (W03)", () => {
  const html = readUtf8("index.html");
  const css = readUtf8("css/site.css");
  const jsFiles = listRuntimeJsFiles();

  // No external <script src>, <link href>, <img src>, or @import/url(http...)
  assert.doesNotMatch(html, /<(script|link|img|iframe)[^>]+(src|href)\s*=\s*["']https?:/i);
  assert.doesNotMatch(css, /https?:\/\//i);

  // Verify any https:// link in HTML is only an informational <a> to the official repo
  const urls = html.match(/https?:\/\/[^\s"'<>]+/g) || [];
  for (const url of urls) {
    assert.equal(url, "https://github.com/Shao-XianHui/CyberTerm");
  }

  for (const f of jsFiles) {
    const src = readUtf8(f);
    assert.doesNotMatch(src, /https?:\/\//i, `${f} must not contain external URLs`);
    assert.doesNotMatch(src, /\bfetch\s*\(/, `${f} must not make network fetch requests`);
    assert.doesNotMatch(src, /\bXMLHttpRequest\b/, `${f} must not use XHR`);
    assert.doesNotMatch(src, /\binnerHTML\b/, `${f} must use textContent instead of innerHTML`);
  }
});

test("initial page load does not statically load esptool-js bundle (W10)", () => {
  const html = readUtf8("index.html");
  const mainJs = readUtf8("js/main.js");
  const flashEngineJs = readUtf8("js/core/flash-engine.js");
  const jsFiles = listRuntimeJsFiles();

  assert.doesNotMatch(html, /<(script|link)[^>]*esptool-js/i);
  assert.doesNotMatch(mainJs, /esptool-js/i);
  for (const f of jsFiles) {
    const src = readUtf8(f);
    assert.doesNotMatch(src, /^\s*import\s+.*esptool-js/m, `${f} must not statically import esptool-js`);
  }
  assert.match(flashEngineJs, /import\(\s*["']\.\.\/\.\.\/vendor\/esptool-js\/bundle\.js["']\s*\)/);
});

test("vendored esptool-js bundle and LICENSE match SHA-256 recorded in vendor/MANIFEST.md (W03)", () => {
  const manifest = readUtf8("vendor/MANIFEST.md");
  const bundleBytes = fs.readFileSync(path.join(websiteDir, "vendor/esptool-js/bundle.js"));
  const licenseBytes = fs.readFileSync(path.join(websiteDir, "vendor/esptool-js/LICENSE"));

  const bundleSha = crypto.createHash("sha256").update(bundleBytes).digest("hex");
  const licenseSha = crypto.createHash("sha256").update(licenseBytes).digest("hex");

  assert.ok(manifest.includes(bundleSha), `MANIFEST.md must record exact bundle.js SHA-256 (${bundleSha})`);
  assert.ok(manifest.includes(licenseSha), `MANIFEST.md must record exact LICENSE SHA-256 (${licenseSha})`);
});

test("index.html includes readable noscript fallback, same-origin favicon, and accessible live status region (W02)", () => {
  const html = readUtf8("index.html");
  assert.match(html, /<noscript>[\s\S]*<\/noscript>/);
  assert.match(html, /aria-live=["']polite["']/);
  assert.match(html, /<details[^>]*>/);
  assert.match(html, /<link\s+rel=["']icon["']\s+href=["']favicon\.svg["']/);
  assert.ok(fs.existsSync(path.join(websiteDir, "favicon.svg")), "favicon.svg must exist");
});
