#!/usr/bin/env node
/**
 * CyberTerm vimer.top Production Deployment Script (Pure Node.js ESM, zero npm deps).
 *
 * Implements the full audited 8-step pipeline:
 *   1. Run full local automated test suite (Node unit + E2E mock + static-audit).
 *   2. Validate target paths strictly (hard-blocked against unsafe/parent/wildcard paths).
 *   3. Create timestamped backup of current production site.
 *   4. Verify backup completeness & SHA-256 hashes BEFORE any target mutation.
 *   5. Clear strictly validated target directory (inplace mode) OR stage atomic release (symlink mode).
 *   6. Copy ONLY the 16 whitelisted static runtime files (zero research/tests/docs/.git).
 *   7. Verify deployed SHA-256 integrity, resource paths, CSP/Permissions-Policy, and HTTPS/HTTP.
 *   8. Automatically restore verified backup on ANY failure after mutation, and verify rollback.
 *
 * Safety:
 * - Production SSH/SCP execution REQUIRES explicit `--confirm-production` AND `--host <user@host>`.
 * - Local offline simulation (`--local-mock-root <tmpDir>`) tests the exact same pipeline and
 *   fault-injection hooks (`--inject-fault=<name>`) without ever touching any remote server.
 */

import fs from "node:fs";
import path from "node:path";
import os from "node:os";
import crypto from "node:crypto";
import http from "node:http";
import https from "node:https";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { BUILD_WHITELIST, DIST_DIR, buildWebsite } from "../scripts/build.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
export const WEBSITE_ROOT = path.resolve(__dirname, "..");

/**
 * Exact runtime static file whitelist for vimer.top (sourced exclusively from website/dist/).
 * Includes built zh-CN (index.html) and en (en/index.html) pages plus static assets.
 * Excludes src/, scripts/, docs/, tests/, deploy/, diag/, research/, .git/, vendor/MANIFEST.md.
 */
export const DEPLOY_WHITELIST = BUILD_WHITELIST;

export const DEFAULT_PROD_TARGET = "/var/www/vimer.top";
export const DEFAULT_PROD_BACKUP_BASE = "/var/www/vimer.top-backups";
export const DEFAULT_PROD_RELEASES_BASE = "/var/www/vimer.top-releases";
export const DEFAULT_VERIFY_URL = "https://vimer.top";

const UNSAFE_POSIX_CHARS_RE = /[;&|`$*?<>'"\\\r\n\0\s]/;
const UNSAFE_MOCK_CHARS_RE = /[;&|`$*?<>'"\r\n\0]/;

export class DeployError extends Error {
  constructor(code, message, detail = "") {
    super(detail ? `${message} (${detail})` : message);
    this.name = "DeployError";
    this.code = code;
    this.detail = detail;
  }
}

export function sha256File(filePath) {
  return crypto.createHash("sha256").update(fs.readFileSync(filePath)).digest("hex");
}

/**
 * Strict target path guard — refuses '/', '/var', '/var/www', '..', wildcards, metacharacters,
 * or any path outside the explicitly permitted vimer.top site root (or tmpdir in local mock mode).
 */
export function assertSafeTargetPath(targetPath, { isLocalMock = false, mockRoot = null } = {}) {
  if (typeof targetPath !== "string" || !targetPath.trim()) {
    throw new DeployError("UNSAFE_PATH", "目标路径为空，已拒绝执行。");
  }
  const unsafeRe = isLocalMock ? UNSAFE_MOCK_CHARS_RE : UNSAFE_POSIX_CHARS_RE;
  if (unsafeRe.test(targetPath) || targetPath.includes("..")) {
    throw new DeployError("UNSAFE_PATH", `目标路径包含非法字符或上级目录跳转：${targetPath}`);
  }

  if (isLocalMock) {
    if (!mockRoot) {
      throw new DeployError("UNSAFE_PATH", "本地模拟模式必须提供 mockRoot。");
    }
    const resolvedMockRoot = path.resolve(mockRoot);
    const resolvedTarget = path.resolve(targetPath);
    const resolvedTmp = path.resolve(os.tmpdir());
    if (!resolvedMockRoot.startsWith(resolvedTmp + path.sep) && resolvedMockRoot !== resolvedTmp) {
      throw new DeployError("UNSAFE_PATH", `本地模拟根目录必须位于系统临时目录 (${resolvedTmp}) 下：${resolvedMockRoot}`);
    }
    if (!resolvedTarget.startsWith(resolvedMockRoot + path.sep)) {
      throw new DeployError("UNSAFE_PATH", `本地模拟目标目录必须严格位于 mockRoot 子目录内：${resolvedTarget}`);
    }
    return resolvedTarget;
  }

  // Production POSIX path enforcement
  const normalized = path.posix.normalize(targetPath);
  const forbidden = new Set(["/", "/var", "/var/www", "/etc", "/home", "/root", "/opt", "/usr", "/tmp"]);
  if (forbidden.has(normalized)) {
    throw new DeployError("UNSAFE_PATH", `禁止对受保护系统目录执行部署/清空操作：${normalized}`);
  }
  if (normalized !== "/var/www/vimer.top" && !normalized.startsWith("/var/www/vimer.top-")) {
    throw new DeployError(
      "UNSAFE_PATH",
      `生产目标路径必须严格为 /var/www/vimer.top（或 /var/www/vimer.top-* 隔离目录），已拒绝：${normalized}`
    );
  }
  return normalized;
}

export function computeLocalWhitelistManifest(distRoot = DIST_DIR) {
  const manifest = {};
  for (const rel of DEPLOY_WHITELIST) {
    const abs = path.join(distRoot, rel);
    if (!fs.existsSync(abs) || !fs.statSync(abs).isFile()) {
      throw new DeployError("MISSING_LOCAL_FILE", `缺少构建产物白名单文件：${rel}（请先运行 npm run build）`);
    }
    manifest[rel] = {
      sha256: sha256File(abs),
      size: fs.statSync(abs).size,
    };
  }
  return manifest;
}

export function runPreDeployLocalTests(websiteRoot = WEBSITE_ROOT) {
  const testsDir = path.join(websiteRoot, "tests");
  const testFiles = [
    "firmware.test.mjs",
    "flasher.test.mjs",
    "core-modules.test.mjs",
    "orchestrator.test.mjs",
    "static-audit.test.mjs",
    "product-copy.test.mjs",
    "local-prod.test.mjs",
  ].map((f) => path.join(testsDir, f));

  try {
    execFileSync(process.execPath, ["--test", ...testFiles], {
      cwd: websiteRoot,
      encoding: "utf8",
      stdio: "pipe",
    });
  } catch (err) {
    const out = (err.stdout || "") + "\n" + (err.stderr || "");
    throw new DeployError("PREDEPLOY_TESTS_FAILED", "部署前本地自动化测试未通过，已终止部署。", out.trim());
  }
  return { passed: true, suiteCount: testFiles.length };
}

function listFilesRecursive(rootDir, prefix = "") {
  const out = {};
  if (!fs.existsSync(rootDir)) return out;
  for (const entry of fs.readdirSync(rootDir, { withFileTypes: true })) {
    const rel = prefix ? `${prefix}/${entry.name}` : entry.name;
    const abs = path.join(rootDir, entry.name);
    if (entry.isDirectory()) {
      Object.assign(out, listFilesRecursive(abs, rel));
    } else if (entry.isFile()) {
      out[rel] = { sha256: sha256File(abs), size: fs.statSync(abs).size };
    }
  }
  return out;
}

function copyDirRecursive(srcDir, dstDir) {
  fs.mkdirSync(dstDir, { recursive: true });
  if (!fs.existsSync(srcDir)) return;
  for (const entry of fs.readdirSync(srcDir, { withFileTypes: true })) {
    const src = path.join(srcDir, entry.name);
    const dst = path.join(dstDir, entry.name);
    if (entry.isDirectory()) {
      copyDirRecursive(src, dst);
    } else if (entry.isFile()) {
      fs.copyFileSync(src, dst);
    }
  }
}

function clearDirectoryContents(dirPath) {
  if (!fs.existsSync(dirPath)) {
    fs.mkdirSync(dirPath, { recursive: true });
    return;
  }
  for (const entry of fs.readdirSync(dirPath)) {
    fs.rmSync(path.join(dirPath, entry), { recursive: true, force: true });
  }
}

function fetchHttpHeadOrGet(urlStr, timeoutMs = 8000) {
  return new Promise((resolve, reject) => {
    const u = new URL(urlStr);
    const client = u.protocol === "https:" ? https : http;
    const req = client.request(
      u,
      { method: "GET", timeout: timeoutMs },
      (res) => {
        const chunks = [];
        res.on("data", (c) => chunks.push(c));
        res.on("end", () => {
          resolve({
            status: res.statusCode,
            headers: res.headers,
            bodyBytes: Buffer.concat(chunks).length,
          });
        });
      }
    );
    req.on("timeout", () => {
      req.destroy(new Error(`HTTP timeout for ${urlStr}`));
    });
    req.on("error", reject);
    req.end();
  });
}

export async function verifyHttpEndpoints(verifyUrl, { checkHttpRedirect = false } = {}) {
  const base = verifyUrl.replace(/\/+$/, "");
  const checks = [];

  if (checkHttpRedirect && base.startsWith("https://")) {
    const httpBase = base.replace(/^https:\/\//, "http://");
    const r = await fetchHttpHeadOrGet(`${httpBase}/`);
    checks.push({ path: "http->https", status: r.status, location: r.headers.location || "" });
    if (r.status !== 301 || !String(r.headers.location || "").startsWith("https://")) {
      throw new DeployError("HTTPS_REDIRECT_FAILED", `HTTP 未正确 301 跳转 HTTPS：status=${r.status}, loc=${r.headers.location}`);
    }
  }

  // Root zh-CN page (/) and English page (/en/) + required security headers
  for (const pagePath of ["/", "/en/"]) {
    const pageRes = await fetchHttpHeadOrGet(`${base}${pagePath}`);
    checks.push({ path: pagePath, status: pageRes.status });
    if (pageRes.status !== 200) {
      throw new DeployError("HTTP_VERIFY_FAILED", `页面 ${pagePath} 返回异常状态码：${pageRes.status}`);
    }
    const csp = String(pageRes.headers["content-security-policy"] || "");
    const perms = String(pageRes.headers["permissions-policy"] || "");
    if (!csp.includes("default-src 'self'")) {
      throw new DeployError("CSP_HEADER_MISSING", `页面 ${pagePath} 缺少预期 Content-Security-Policy 响应头。`);
    }
    if (!perms.includes("serial=(self)")) {
      throw new DeployError("PERMS_HEADER_MISSING", `页面 ${pagePath} 缺少 Permissions-Policy: serial=(self) 响应头。`);
    }
  }

  // Key runtime assets must return 200
  const requiredAssets = [
    "/favicon.svg",
    "/css/site.css",
    "/images/hero-hardware.webp",
    "/js/product-copy.js",
    "/js/i18n.js",
    "/js/main.js",
    "/js/core/orchestrator.js",
    "/vendor/esptool-js/bundle.js",
  ];
  for (const p of requiredAssets) {
    const r = await fetchHttpHeadOrGet(`${base}${p}`);
    checks.push({ path: p, status: r.status, contentType: r.headers["content-type"] || "" });
    if (r.status !== 200 || r.bodyBytes <= 0) {
      throw new DeployError("ASSET_VERIFY_FAILED", `静态资源校验失败：${p} -> HTTP ${r.status}`);
    }
  }

  // Forbidden / non-existent paths must return 404
  for (const forbiddenPath of ["/does-not-exist", "/.git/config", "/research/"]) {
    const r = await fetchHttpHeadOrGet(`${base}${forbiddenPath}`);
    checks.push({ path: forbiddenPath, status: r.status });
    if (r.status !== 404) {
      throw new DeployError("FORBIDDEN_PATH_EXPOSED", `禁止路径未返回 404：${forbiddenPath} -> HTTP ${r.status}`);
    }
  }

  return checks;
}

/**
 * Local Mock Transport (100% offline filesystem simulation for automated verification & fault injection).
 */
function createLocalMockTransport({ targetDir, backupBase, releasesBase, mockRoot, injectFault = null }) {
  const safeTarget = assertSafeTargetPath(targetDir, { isLocalMock: true, mockRoot });
  const safeBackupBase = assertSafeTargetPath(backupBase, { isLocalMock: true, mockRoot });
  const safeReleasesBase = assertSafeTargetPath(releasesBase, { isLocalMock: true, mockRoot });

  return {
    kind: "local-mock",
    targetPath: safeTarget,

    async getSymlinkTarget() {
      try {
        if (fs.lstatSync(safeTarget).isSymbolicLink()) {
          return fs.readlinkSync(safeTarget);
        }
      } catch (_) {}
      return null;
    },

    async getManifest(dirPath = safeTarget) {
      return listFilesRecursive(dirPath);
    },

    async createAndVerifyBackup(stamp) {
      const backupDir = path.join(safeBackupBase, stamp);
      fs.mkdirSync(backupDir, { recursive: true });
      const origManifest = listFilesRecursive(safeTarget);
      copyDirRecursive(safeTarget, backupDir);

      if (injectFault === "backup_verify") {
        // Simulate corrupted/incomplete backup before touching production
        const firstKey = Object.keys(origManifest)[0];
        if (firstKey) fs.writeFileSync(path.join(backupDir, firstKey), "CORRUPTED_BACKUP");
      }

      const backupManifest = listFilesRecursive(backupDir);
      const origKeys = Object.keys(origManifest).sort();
      const backupKeys = Object.keys(backupManifest).sort();
      if (JSON.stringify(origKeys) !== JSON.stringify(backupKeys)) {
        throw new DeployError("BACKUP_VERIFY_FAILED", "备份文件数量与生产源目录不一致，已终止部署。");
      }
      for (const k of origKeys) {
        if (origManifest[k].sha256 !== backupManifest[k].sha256) {
          throw new DeployError("BACKUP_VERIFY_FAILED", `备份文件哈希校验不一致：${k}，已终止部署。`);
        }
      }
      return { backupDir, origManifest };
    },

    async clearTarget() {
      clearDirectoryContents(safeTarget);
    },

    async copyWhitelistTo(dstDir, websiteRoot) {
      fs.mkdirSync(dstDir, { recursive: true });
      let copied = 0;
      for (const rel of DEPLOY_WHITELIST) {
        copied += 1;
        if (injectFault === "copy_midway" && copied === 5) {
          throw new DeployError("COPY_FAILED", "模拟故障注入：复制第 5 个静态文件时中断。");
        }
        const src = path.join(websiteRoot, rel);
        const dst = path.join(dstDir, rel);
        fs.mkdirSync(path.dirname(dst), { recursive: true });
        fs.copyFileSync(src, dst);
      }
      if (injectFault === "integrity_corrupt") {
        fs.appendFileSync(path.join(dstDir, "js/core/orchestrator.js"), "\n// CORRUPTED\n");
      }
    },

    async stageAndSwitchSymlink(stamp, websiteRoot) {
      const releaseDir = path.join(safeReleasesBase, stamp);
      await this.copyWhitelistTo(releaseDir, websiteRoot);
      // On Windows, directory junctions work without Administrator privileges
      if (fs.existsSync(safeTarget)) {
        fs.rmSync(safeTarget, { recursive: true, force: true });
      }
      fs.symlinkSync(releaseDir, safeTarget, process.platform === "win32" ? "junction" : "dir");
      return { releaseDir };
    },

    async restoreFromBackup(backupDir, expectedManifest) {
      clearDirectoryContents(safeTarget);
      copyDirRecursive(backupDir, safeTarget);
      const restored = listFilesRecursive(safeTarget);
      for (const [k, v] of Object.entries(expectedManifest)) {
        if (!restored[k] || restored[k].sha256 !== v.sha256) {
          throw new DeployError("ROLLBACK_VERIFY_FAILED", `回滚校验失败：${k}`);
        }
      }
      return { restoredCount: Object.keys(restored).length };
    },

    async switchSymlinkBack(prevTarget, expectedManifest) {
      if (fs.existsSync(safeTarget)) {
        fs.rmSync(safeTarget, { recursive: true, force: true });
      }
      fs.symlinkSync(prevTarget, safeTarget, process.platform === "win32" ? "junction" : "dir");
      const restored = listFilesRecursive(safeTarget);
      for (const [k, v] of Object.entries(expectedManifest)) {
        if (!restored[k] || restored[k].sha256 !== v.sha256) {
          throw new DeployError("ROLLBACK_VERIFY_FAILED", `软链接回滚校验失败：${k}`);
        }
      }
      return { restoredTarget: prevTarget, restoredCount: Object.keys(restored).length };
    },
  };
}

/**
 * Production OpenSSH Transport (NEVER invoked unless --confirm-production is explicitly provided).
 */
function createSshTransport({ host, port = 22, identityFile = null, targetDir, backupBase, releasesBase }) {
  const safeTarget = assertSafeTargetPath(targetDir, { isLocalMock: false });
  const safeBackupBase = assertSafeTargetPath(backupBase, { isLocalMock: false });
  const safeReleasesBase = assertSafeTargetPath(releasesBase, { isLocalMock: false });
  if (!host || UNSAFE_POSIX_CHARS_RE.test(host)) {
    throw new DeployError("INVALID_HOST", `无效的 SSH 主机参数：${host}`);
  }

  const sshBaseArgs = ["-p", String(port), "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=accept-new"];
  const scpBaseArgs = ["-P", String(port), "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=accept-new"];
  if (identityFile) {
    sshBaseArgs.push("-i", identityFile);
    scpBaseArgs.push("-i", identityFile);
  }

  const sshRun = (remoteCmd) =>
    execFileSync("ssh", [...sshBaseArgs, host, remoteCmd], { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 });

  const parseSha256Output = (out) => {
    const map = {};
    for (const line of out.split(/\r?\n/)) {
      const m = line.trim().match(/^([0-9a-f]{64})\s+\.\/(.+)$/);
      if (m) map[m[2]] = { sha256: m[1] };
    }
    return map;
  };

  return {
    kind: "ssh",
    targetPath: safeTarget,

    async getSymlinkTarget() {
      const out = sshRun(`if [ -L '${safeTarget}' ]; then readlink -f '${safeTarget}'; fi`).trim();
      return out || null;
    },

    async getManifest(dirPath = safeTarget) {
      const safe = assertSafeTargetPath(dirPath, { isLocalMock: false });
      const out = sshRun(`if [ -d '${safe}' ]; then cd '${safe}' && find . -type f -print0 | xargs -0 -r sha256sum; fi`);
      return parseSha256Output(out);
    },

    async createAndVerifyBackup(stamp) {
      const backupDir = `${safeBackupBase}/${stamp}`;
      const origManifest = await this.getManifest(safeTarget);
      sshRun(
        `sudo mkdir -p '${backupDir}' && if [ -d '${safeTarget}' ]; then sudo cp -a '${safeTarget}/.' '${backupDir}/'; fi`
      );
      const backupManifest = await this.getManifest(backupDir);
      const origKeys = Object.keys(origManifest).sort();
      const backupKeys = Object.keys(backupManifest).sort();
      if (JSON.stringify(origKeys) !== JSON.stringify(backupKeys)) {
        throw new DeployError("BACKUP_VERIFY_FAILED", "远端备份文件清单与当前生产目录不一致，已终止部署。");
      }
      for (const k of origKeys) {
        if (origManifest[k].sha256 !== backupManifest[k].sha256) {
          throw new DeployError("BACKUP_VERIFY_FAILED", `远端备份文件哈希校验失败：${k}`);
        }
      }
      return { backupDir, origManifest };
    },

    async clearTarget() {
      // Strictly clears children inside safeTarget without removing safeTarget itself or traversing outside
      sshRun(`sudo find '${safeTarget}' -mindepth 1 -maxdepth 1 -exec rm -rf -- {} +`);
    },

    async copyWhitelistTo(dstDir, websiteRoot) {
      const safeDst = assertSafeTargetPath(dstDir, { isLocalMock: false });
      const tmpStage = `/tmp/cyberterm-stage-${Date.now()}`;
      sshRun(`rm -rf '${tmpStage}' && mkdir -p '${tmpStage}/en' '${tmpStage}/css' '${tmpStage}/images' '${tmpStage}/js/core' '${tmpStage}/vendor/esptool-js'`);
      try {
        for (const rel of DEPLOY_WHITELIST) {
          execFileSync("scp", [...scpBaseArgs, path.join(websiteRoot, rel), `${host}:${tmpStage}/${rel}`], {
            encoding: "utf8",
          });
        }
        sshRun(
          `sudo mkdir -p '${safeDst}' && sudo cp -a '${tmpStage}/.' '${safeDst}/' && sudo find '${safeDst}' -type d -exec chmod 755 {} + && sudo find '${safeDst}' -type f -exec chmod 644 {} +`
        );
      } finally {
        sshRun(`rm -rf '${tmpStage}'`);
      }
    },

    async stageAndSwitchSymlink(stamp, websiteRoot) {
      const releaseDir = `${safeReleasesBase}/${stamp}`;
      await this.copyWhitelistTo(releaseDir, websiteRoot);
      sshRun(`sudo ln -sfn '${releaseDir}' '${safeTarget}'`);
      return { releaseDir };
    },

    async restoreFromBackup(backupDir, expectedManifest) {
      const safeBackup = assertSafeTargetPath(backupDir, { isLocalMock: false });
      await this.clearTarget();
      sshRun(`sudo cp -a '${safeBackup}/.' '${safeTarget}/'`);
      const restored = await this.getManifest(safeTarget);
      for (const [k, v] of Object.entries(expectedManifest)) {
        if (!restored[k] || restored[k].sha256 !== v.sha256) {
          throw new DeployError("ROLLBACK_VERIFY_FAILED", `远端回滚校验失败：${k}`);
        }
      }
      return { restoredCount: Object.keys(restored).length };
    },

    async switchSymlinkBack(prevTarget, expectedManifest) {
      const safePrev = assertSafeTargetPath(prevTarget, { isLocalMock: false });
      sshRun(`sudo ln -sfn '${safePrev}' '${safeTarget}'`);
      const restored = await this.getManifest(safeTarget);
      for (const [k, v] of Object.entries(expectedManifest)) {
        if (!restored[k] || restored[k].sha256 !== v.sha256) {
          throw new DeployError("ROLLBACK_VERIFY_FAILED", `远端软链接回滚校验失败：${k}`);
        }
      }
      return { restoredTarget: safePrev, restoredCount: Object.keys(restored).length };
    },
  };
}

/**
 * Execute the audited 8-step deployment pipeline.
 */
export async function runDeployment(options = {}) {
  const {
    mode = "inplace", // "inplace" (backup + clear + copy) | "symlink" (atomic release dir + symlink)
    websiteRoot = WEBSITE_ROOT,
    localMockRoot = null,
    targetDir = localMockRoot ? path.join(localMockRoot, "vimer.top") : DEFAULT_PROD_TARGET,
    backupBase = localMockRoot ? path.join(localMockRoot, "vimer.top-backups") : DEFAULT_PROD_BACKUP_BASE,
    releasesBase = localMockRoot ? path.join(localMockRoot, "vimer.top-releases") : DEFAULT_PROD_RELEASES_BASE,
    verifyUrl = DEFAULT_VERIFY_URL,
    host = null,
    port = 22,
    identityFile = null,
    confirmProduction = false,
    skipPreDeployTests = false,
    injectFault = null,
    onLog = (msg) => console.log(msg),
  } = options;

  if (mode !== "inplace" && mode !== "symlink") {
    throw new DeployError("INVALID_MODE", `不支持的部署模式：${mode}（仅支持 inplace 或 symlink）`);
  }

  const isLocalMock = Boolean(localMockRoot);
  if (!isLocalMock && !confirmProduction) {
    throw new DeployError(
      "PRODUCTION_CONFIRM_REQUIRED",
      "生产部署必须显式传入 --confirm-production 与 --host <user@vimer.top>，禁止意外连接生产服务器。"
    );
  }

  const audit = {
    startedAt: new Date().toISOString(),
    mode,
    isLocalMock,
    targetDir,
    verifyUrl,
    injectFault: injectFault || null,
    steps: [],
    rollbackExecuted: false,
    rollbackVerified: false,
    ok: false,
  };

  const stepLog = (id, name, status, detail = "") => {
    audit.steps.push({ id, name, status, detail, at: new Date().toISOString() });
    onLog(`[${id}] ${name}: ${status}${detail ? ` — ${detail}` : ""}`);
  };

  // Step 0: Build independent static release directory (isolated temp dist in local mock to avoid parallel races)
  const distDir = isLocalMock ? path.join(localMockRoot, "_built-dist") : path.join(websiteRoot, "dist");
  const buildInfo = buildWebsite({ distDir, syncProductCopyModule: !isLocalMock });
  stepLog("D0", "构建独立静态发布产物", "PASS", `${buildInfo.fileCount} 个文件, ${buildInfo.totalBytes} B (${distDir})`);

  // Step 1: Pre-deploy local automated tests + built dist/ SHA-256 manifest
  if (!skipPreDeployTests) {
    const testRes = runPreDeployLocalTests(websiteRoot);
    stepLog("D1", "运行本地完整自动化测试", "PASS", `${testRes.suiteCount} 个测试套件全部通过`);
  } else {
    stepLog("D1", "运行本地完整自动化测试", "SKIPPED", "调用方指定跳过（仅限重复故障注入子测试）");
  }

  const localManifest = computeLocalWhitelistManifest(distDir);
  stepLog("D2", "生成构建产物白名单 SHA-256 清单", "PASS", `共 ${Object.keys(localManifest).length} 个静态发布文件`);

  // Step 2: Create strictly guarded transport
  const transport = isLocalMock
    ? createLocalMockTransport({ targetDir, backupBase, releasesBase, mockRoot: localMockRoot, injectFault })
    : createSshTransport({ host, port, identityFile, targetDir, backupBase, releasesBase });

  const stamp = new Date().toISOString().replace(/[-:T]/g, "").slice(0, 14) + "-" + Math.random().toString(16).slice(2, 6);
  const prevSymlinkTarget = mode === "symlink" ? await transport.getSymlinkTarget() : null;

  // Step 3 & 4: Automatic backup + SHA-256 verification BEFORE touching target
  const { backupDir, origManifest } = await transport.createAndVerifyBackup(stamp);
  audit.backupDir = backupDir;
  stepLog("D3-D4", "自动备份当前生产网站并核验备份完整性", "PASS", `backup=${backupDir}, files=${Object.keys(origManifest).length}`);

  let targetMutated = false;
  try {
    if (mode === "inplace") {
      // Step 5: Clear validated target directory
      targetMutated = true;
      await transport.clearTarget();
      stepLog("D5", "清空严格受限目标目录", "PASS", transport.targetPath);

      // Step 6: Copy only built dist/ whitelisted files
      await transport.copyWhitelistTo(transport.targetPath, distDir);
      stepLog("D6", "复制构建产物白名单文件", "PASS", `${DEPLOY_WHITELIST.length} 个文件`);
    } else {
      // Optional safer atomic symlink release mode
      targetMutated = true;
      const { releaseDir } = await transport.stageAndSwitchSymlink(stamp, distDir);
      audit.releaseDir = releaseDir;
      stepLog("D5-D6", "原子发布构建产物目录并切换软链接", "PASS", `${transport.targetPath} -> ${releaseDir}`);
    }

    // Step 7a: Verify deployed file integrity (exact SHA-256 + no extra files)
    const deployedManifest = await transport.getManifest(transport.targetPath);
    const expectedKeys = Object.keys(localManifest).sort();
    const deployedKeys = Object.keys(deployedManifest).sort();
    if (JSON.stringify(expectedKeys) !== JSON.stringify(deployedKeys)) {
      throw new DeployError(
        "INTEGRITY_FILELIST_MISMATCH",
        `部署文件集合不匹配：预期 ${expectedKeys.length} 个，实际 ${deployedKeys.length} 个。`
      );
    }
    for (const k of expectedKeys) {
      if (localManifest[k].sha256 !== deployedManifest[k].sha256) {
        throw new DeployError("INTEGRITY_SHA_MISMATCH", `部署文件哈希校验失败：${k}`);
      }
    }
    stepLog("D7a", "校验已部署文件 SHA-256 完整性", "PASS", `${expectedKeys.length}/${expectedKeys.length} 完全一致`);

    // Step 7b: Verify live resource paths, CSP/Permissions-Policy, and HTTPS/HTTP
    if (injectFault === "http_verify") {
      throw new DeployError("HTTP_VERIFY_FAILED", "模拟故障注入：HTTPS/资源路径健康检查失败。");
    }
    const httpChecks = await verifyHttpEndpoints(verifyUrl, { checkHttpRedirect: !isLocalMock });
    stepLog("D7b", "验证资源路径、安全头与 HTTPS/HTTP 响应", "PASS", `${httpChecks.length} 项端点检查全部通过`);

    audit.ok = true;
    audit.completedAt = new Date().toISOString();
    return audit;
  } catch (err) {
    stepLog("ERR", "部署流程检测到失败", "FAIL", err.message);
    audit.error = { code: err.code || "DEPLOY_FAILED", message: err.message };

    // Step 8: Automatic rollback if target was mutated
    if (targetMutated) {
      audit.rollbackExecuted = true;
      onLog("[D8] 触发自动回滚，恢复部署前已验证备份…");
      if (mode === "symlink" && prevSymlinkTarget) {
        await transport.switchSymlinkBack(prevSymlinkTarget, origManifest);
      } else {
        await transport.restoreFromBackup(backupDir, origManifest);
      }
      audit.rollbackVerified = true;
      stepLog("D8", "自动恢复备份并复核原始站点完整性", "PASS", `已逐字节恢复 ${Object.keys(origManifest).length} 个文件`);
    }

    audit.completedAt = new Date().toISOString();
    err.audit = audit;
    throw err;
  }
}

function parseCliArgs(argv) {
  const args = {};
  for (let i = 0; i < argv.length; i++) {
    const tok = argv[i];
    if (tok === "--confirm-production") args.confirmProduction = true;
    else if (tok === "--skip-tests") args.skipPreDeployTests = true;
    else if (tok.startsWith("--mode=")) args.mode = tok.slice("--mode=".length);
    else if (tok.startsWith("--host=")) args.host = tok.slice("--host=".length);
    else if (tok.startsWith("--port=")) args.port = Number(tok.slice("--port=".length));
    else if (tok.startsWith("--identity=")) args.identityFile = tok.slice("--identity=".length);
    else if (tok.startsWith("--target=")) args.targetDir = tok.slice("--target=".length);
    else if (tok.startsWith("--verify-url=")) args.verifyUrl = tok.slice("--verify-url=".length);
    else if (tok.startsWith("--local-mock-root=")) args.localMockRoot = tok.slice("--local-mock-root=".length);
    else if (tok.startsWith("--inject-fault=")) args.injectFault = tok.slice("--inject-fault=".length);
    else if (tok === "--help" || tok === "-h") args.help = true;
  }
  return args;
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  const args = parseCliArgs(process.argv.slice(2));
  if (args.help) {
    console.log(`Usage: node website/deploy/deploy-vimer.mjs [options]
  --mode=inplace|symlink          Deployment mode (default: inplace backup+clear+copy; symlink for atomic release)
  --host=<user@vimer.top>         SSH target host (required for production)
  --port=<22>                     SSH port
  --identity=<path>               Optional SSH private key path
  --target=</var/www/vimer.top>   Strictly validated target directory
  --verify-url=<https://vimer.top> Verification base URL
  --confirm-production            Explicit guard required before any SSH/production connection
  --local-mock-root=<tmpDir>      Offline local simulation root inside os.tmpdir()
  --inject-fault=<type>           Fault injection for local mock (backup_verify|copy_midway|integrity_corrupt|http_verify)`);
    process.exit(0);
  }
  runDeployment(args)
    .then((audit) => {
      console.log(JSON.stringify(audit, null, 2));
      process.exit(0);
    })
    .catch((err) => {
      console.error(`DEPLOY_ERROR [${err.code || "UNKNOWN"}]: ${err.message}`);
      if (err.audit) console.error(JSON.stringify(err.audit, null, 2));
      process.exit(1);
    });
}
