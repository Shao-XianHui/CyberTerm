import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import http from "node:http";

import {
  DEPLOY_WHITELIST,
  assertSafeTargetPath,
  runDeployment,
  sha256File,
} from "../deploy/deploy-vimer.mjs";

const VIMER_CSP =
  "default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self'; font-src 'self'; connect-src 'none'; object-src 'none'; base-uri 'self'; form-action 'none'; frame-ancestors 'none'";
const VIMER_PERMS = "serial=(self), camera=(), microphone=(), geolocation=()";

function startMockNginx(siteRootDir) {
  return new Promise((resolve) => {
    const server = http.createServer((req, res) => {
      const u = new URL(req.url || "/", "http://127.0.0.1");
      let rel = decodeURIComponent(u.pathname);
      if (rel === "/") rel = "/index.html";
      else if (rel === "/en/") rel = "/en/index.html";
      if (rel.startsWith("/.") || rel.startsWith("/research/") || rel.startsWith("/tests/")) {
        res.writeHead(404);
        res.end("Not Found");
        return;
      }
      const target = path.resolve(siteRootDir, "." + rel);
      if (!fs.existsSync(target) || !fs.statSync(target).isFile()) {
        res.writeHead(404);
        res.end("Not Found");
        return;
      }
      res.writeHead(200, {
        "Content-Type": rel.endsWith(".js")
          ? "text/javascript; charset=utf-8"
          : rel.endsWith(".css")
            ? "text/css; charset=utf-8"
            : rel.endsWith(".svg")
              ? "image/svg+xml"
              : rel.endsWith(".webp")
                ? "image/webp"
                : "text/html; charset=utf-8",
        "Content-Security-Policy": VIMER_CSP,
        "Permissions-Policy": VIMER_PERMS,
        "Cache-Control": rel === "/index.html" || rel === "/en/index.html" ? "no-cache, must-revalidate" : "public, max-age=3600, must-revalidate",
      });
      fs.createReadStream(target).pipe(res);
    });
    server.listen(0, "127.0.0.1", () => {
      resolve({ server, verifyUrl: `http://127.0.0.1:${server.address().port}` });
    });
  });
}

function seedMockProductionSite(rootDir, { useSymlink = false } = {}) {
  const mockRoot = fs.mkdtempSync(path.join(os.tmpdir(), "cyberterm-deploy-mock-"));
  const targetDir = path.join(mockRoot, "vimer.top");
  const releasesBase = path.join(mockRoot, "vimer.top-releases");
  const backupBase = path.join(mockRoot, "vimer.top-backups");
  fs.mkdirSync(releasesBase, { recursive: true });
  fs.mkdirSync(backupBase, { recursive: true });

  const initialDir = useSymlink ? path.join(releasesBase, "20260101-prev") : targetDir;
  fs.mkdirSync(path.join(initialDir, "js"), { recursive: true });
  fs.writeFileSync(path.join(initialDir, "index.html"), "<html>OLD_V01_PROD</html>", "utf8");
  fs.writeFileSync(path.join(initialDir, "js/legacy.js"), "console.log('old');", "utf8");

  if (useSymlink) {
    fs.symlinkSync(initialDir, targetDir, process.platform === "win32" ? "junction" : "dir");
  }
  const oldIndexSha = sha256File(path.join(initialDir, "index.html"));
  const oldLegacySha = sha256File(path.join(initialDir, "js/legacy.js"));
  return { mockRoot, targetDir, releasesBase, backupBase, initialDir, oldIndexSha, oldLegacySha };
}

test("Path safety guard blocks dangerous paths and requires --confirm-production", async () => {
  for (const bad of ["/", "/var", "/var/www", "/etc", "/home/user", "/var/www/vimer.top/../etc", "/var/www/vimer.top;rm -rf /", ""]) {
    assert.throws(() => assertSafeTargetPath(bad, { isLocalMock: false }), (e) => e.code === "UNSAFE_PATH");
  }
  assert.equal(assertSafeTargetPath("/var/www/vimer.top", { isLocalMock: false }), "/var/www/vimer.top");

  await assert.rejects(
    () => runDeployment({ host: "root@vimer.top", confirmProduction: false }),
    (e) => e.code === "PRODUCTION_CONFIRM_REQUIRED"
  );
});

test("Local mock inplace deployment: builds dist/, runs full pre-deploy tests, backs up, clears, copies 23 whitelisted built files, verifies SHA-256 & HTTP (/ and /en/)", async () => {
  const env = seedMockProductionSite();
  const { server, verifyUrl } = await startMockNginx(env.targetDir);
  try {
    const audit = await runDeployment({
      mode: "inplace",
      localMockRoot: env.mockRoot,
      verifyUrl,
      skipPreDeployTests: false, // Runs ALL real local tests (firmware, flasher, core, orchestrator, static-audit)!
      onLog: () => {},
    });

    assert.equal(audit.ok, true);
    assert.equal(audit.rollbackExecuted, false);
    // Old stale file must be cleared
    assert.equal(fs.existsSync(path.join(env.targetDir, "js/legacy.js")), false);
    // All 16 whitelisted files must exist
    for (const rel of DEPLOY_WHITELIST) {
      assert.equal(fs.existsSync(path.join(env.targetDir, rel)), true, `Missing deployed file ${rel}`);
    }
    // Research/tests/docs must NOT be copied
    assert.equal(fs.existsSync(path.join(env.targetDir, "research")), false);
    assert.equal(fs.existsSync(path.join(env.targetDir, "tests")), false);
    // Backup must contain original site
    assert.equal(sha256File(path.join(audit.backupDir, "index.html")), env.oldIndexSha);
  } finally {
    server.close();
    fs.rmSync(env.mockRoot, { recursive: true, force: true });
  }
});

test("Local mock symlink atomic deployment switches symlink and preserves previous release", async () => {
  const env = seedMockProductionSite(null, { useSymlink: true });
  const { server, verifyUrl } = await startMockNginx(env.targetDir);
  try {
    const audit = await runDeployment({
      mode: "symlink",
      localMockRoot: env.mockRoot,
      verifyUrl,
      skipPreDeployTests: true,
      onLog: () => {},
    });

    assert.equal(audit.ok, true);
    assert.ok(audit.releaseDir);
    assert.equal(fs.existsSync(path.join(env.targetDir, "js/core/orchestrator.js")), true);
    // Previous release directory remains untouched for instant rollback
    assert.equal(sha256File(path.join(env.initialDir, "index.html")), env.oldIndexSha);
  } finally {
    server.close();
    fs.rmSync(env.mockRoot, { recursive: true, force: true });
  }
});

test("Fault injection: backup verification failure aborts BEFORE clearing production", async () => {
  const env = seedMockProductionSite();
  const { server, verifyUrl } = await startMockNginx(env.targetDir);
  try {
    await assert.rejects(
      () =>
        runDeployment({
          mode: "inplace",
          localMockRoot: env.mockRoot,
          verifyUrl,
          skipPreDeployTests: true,
          injectFault: "backup_verify",
          onLog: () => {},
        }),
      (e) => e.code === "BACKUP_VERIFY_FAILED"
    );
    // Original production site untouched
    assert.equal(sha256File(path.join(env.targetDir, "index.html")), env.oldIndexSha);
    assert.equal(sha256File(path.join(env.targetDir, "js/legacy.js")), env.oldLegacySha);
  } finally {
    server.close();
    fs.rmSync(env.mockRoot, { recursive: true, force: true });
  }
});

test("Fault injection: copy failure, integrity mismatch, and HTTP failure all auto-rollback byte-for-byte", async () => {
  for (const fault of ["copy_midway", "integrity_corrupt", "http_verify"]) {
    const env = seedMockProductionSite();
    const { server, verifyUrl } = await startMockNginx(env.targetDir);
    try {
      let caught = null;
      try {
        await runDeployment({
          mode: "inplace",
          localMockRoot: env.mockRoot,
          verifyUrl,
          skipPreDeployTests: true,
          injectFault: fault,
          onLog: () => {},
        });
      } catch (err) {
        caught = err;
      }
      assert.ok(caught, `Expected failure for fault=${fault}`);
      assert.equal(caught.audit.rollbackExecuted, true, `Expected rollbackExecuted for fault=${fault}`);
      assert.equal(caught.audit.rollbackVerified, true, `Expected rollbackVerified for fault=${fault}`);
      // Original production files restored byte-for-byte; new files gone
      assert.equal(sha256File(path.join(env.targetDir, "index.html")), env.oldIndexSha);
      assert.equal(sha256File(path.join(env.targetDir, "js/legacy.js")), env.oldLegacySha);
      assert.equal(fs.existsSync(path.join(env.targetDir, "js/core/orchestrator.js")), false);
    } finally {
      server.close();
      fs.rmSync(env.mockRoot, { recursive: true, force: true });
    }
  }
});

test("Fault injection (symlink mode): HTTP failure atomically rolls symlink back to previous release", async () => {
  const env = seedMockProductionSite(null, { useSymlink: true });
  const { server, verifyUrl } = await startMockNginx(env.targetDir);
  try {
    let caught = null;
    try {
      await runDeployment({
        mode: "symlink",
        localMockRoot: env.mockRoot,
        verifyUrl,
        skipPreDeployTests: true,
        injectFault: "http_verify",
        onLog: () => {},
      });
    } catch (err) {
      caught = err;
    }
    assert.ok(caught);
    assert.equal(caught.audit.rollbackExecuted, true);
    assert.equal(caught.audit.rollbackVerified, true);
    assert.equal(sha256File(path.join(env.targetDir, "index.html")), env.oldIndexSha);
    assert.equal(fs.existsSync(path.join(env.targetDir, "js/core/orchestrator.js")), false);
  } finally {
    server.close();
    fs.rmSync(env.mockRoot, { recursive: true, force: true });
  }
});
