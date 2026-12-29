import test from "node:test";
import assert from "node:assert/strict";
import http from "node:http";
import https from "node:https";
import os from "node:os";
import path from "node:path";
import fs from "node:fs";
import crypto from "node:crypto";
import { createLocalProdServers, DIST_DIR, PRODUCTION_WHITELIST, VIMER_HEADERS } from "../local-prod/server.mjs";

function fetchRaw(urlStr, method = "GET") {
  return new Promise((resolve, reject) => {
    const u = new URL(urlStr);
    const mod = u.protocol === "https:" ? https : http;
    const req = mod.request(u, { method, rejectUnauthorized: false, timeout: 4000 }, (res) => {
      const chunks = [];
      res.on("data", (c) => chunks.push(c));
      res.on("end", () => resolve({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks) }));
    });
    req.on("error", reject);
    req.end();
  });
}

test("Local Production-like server serves built website/dist/ with HTTP->HTTPS 301, / & /en/ routes, vimer.top headers, and 404 isolation", async () => {
  const certDir = fs.mkdtempSync(path.join(os.tmpdir(), "cyberterm-localprod-test-"));
  const needsBuild = !fs.existsSync(path.join(DIST_DIR, "index.html")) || !fs.existsSync(path.join(DIST_DIR, "en", "index.html"));
  const srv = createLocalProdServers({ httpPort: 0, httpsPort: 0, certDir, autoBuild: needsBuild });
  const info = await srv.start();
  try {
    // 1. HTTP 301 redirect to HTTPS
    const redir = await fetchRaw(`${info.httpUrl}/en/`, "HEAD");
    assert.equal(redir.status, 301);
    assert.equal(redir.headers.location, `https://localhost:${info.httpsPort}/en/`);

    // 2. HTTPS / (zh-CN) and /en/ (en) + /en -> 301 /en/
    const root = await fetchRaw(`${info.httpsUrl}/`, "GET");
    assert.equal(root.status, 200);
    assert.equal(root.headers["content-security-policy"], VIMER_HEADERS.CSP);
    assert.equal(root.headers["permissions-policy"], VIMER_HEADERS.PERMISSIONS_POLICY);
    assert.equal(root.headers["x-content-type-options"], "nosniff");
    assert.equal(root.headers["referrer-policy"], "no-referrer");
    assert.equal(root.headers["cache-control"], "no-cache, must-revalidate");
    assert.match(root.body.toString("utf8"), /<html lang="zh-CN">/);

    const enSlashRedir = await fetchRaw(`${info.httpsUrl}/en`, "HEAD");
    assert.equal(enSlashRedir.status, 301);
    assert.equal(enSlashRedir.headers.location, "/en/");

    const enRoot = await fetchRaw(`${info.httpsUrl}/en/`, "GET");
    assert.equal(enRoot.status, 200);
    assert.equal(enRoot.headers["content-security-policy"], VIMER_HEADERS.CSP);
    assert.equal(enRoot.headers["permissions-policy"], VIMER_HEADERS.PERMISSIONS_POLICY);
    assert.equal(enRoot.headers["cache-control"], "no-cache, must-revalidate");
    assert.match(enRoot.body.toString("utf8"), /<html lang="en">/);

    // 3. Every one of the 19 whitelisted built dist/ files is served 200 AND matches dist/ byte-for-byte
    for (const rel of PRODUCTION_WHITELIST) {
      const res = await fetchRaw(`${info.httpsUrl}/${rel}`, "GET");
      assert.equal(res.status, 200, `Whitelisted built file /${rel} should return 200`);
      const diskHash = crypto.createHash("sha256").update(fs.readFileSync(path.join(DIST_DIR, rel))).digest("hex");
      const servedHash = crypto.createHash("sha256").update(res.body).digest("hex");
      assert.equal(servedHash, diskHash, `Served /${rel} must match built website/dist/ artifact byte-for-byte`);
      if (rel.endsWith(".js")) {
        assert.match(String(res.headers["content-type"]), /javascript/i);
        assert.equal(res.headers["cache-control"], "public, max-age=3600, must-revalidate");
      }
    }

    // 4. Non-whitelisted source templates, build scripts, tests, research, and hidden paths strictly return 404
    for (const blocked of [
      "/src/templates/page.html",
      "/scripts/build.mjs",
      "/package.json",
      "/README.md",
      "/tests/firmware.test.mjs",
      "/research/package.json",
      "/docs/web-flash-research.md",
      "/diag/index.html",
      "/deploy/DEPLOY.md",
      "/local-prod/server.mjs",
      "/skills/README.md",
      "/.git/config",
      "/../.gitignore",
    ]) {
      const res = await fetchRaw(`${info.httpsUrl}${blocked}`, "HEAD");
      assert.equal(res.status, 404, `Non-whitelisted path ${blocked} must return 404`);
    }

    // 5. Mutating methods (POST) rejected with 405
    const postRes = await fetchRaw(`${info.httpsUrl}/`, "POST");
    assert.equal(postRes.status, 405);
  } finally {
    await srv.stop();
    fs.rmSync(certDir, { recursive: true, force: true });
  }
});
