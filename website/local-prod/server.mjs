#!/usr/bin/env node
/**
 * CyberTerm Local Production-like HTTPS + HTTP(301) Static Server.
 *
 * Strictly replicates website/deploy/nginx-vimer.top.conf:
 * - Serves ONLY the 16 whitelisted production runtime files (blocks /tests/, /docs/,
 *   /research/, /diag/, /deploy/, /local-prod/, /skills/, /.git/, package.json with 404).
 * - HTTP listener issues 301 redirect to HTTPS (matching vimer.top port 80).
 * - HTTPS listener serves exact production CSP, Permissions-Policy, Cache-Control,
 *   X-Content-Type-Options, Referrer-Policy, and ES Module MIME types.
 * - Never connects to vimer.top or any external host.
 */

import http from "node:http";
import https from "node:https";
import fs from "node:fs";
import path from "node:path";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
export const WEBSITE_ROOT = path.resolve(__dirname, "..");
export const RUNTIME_DIR = path.join(WEBSITE_ROOT, ".local-prod");
export const CERT_DIR = path.join(RUNTIME_DIR, "certs");

export const PRODUCTION_WHITELIST = Object.freeze([
  "index.html",
  "favicon.svg",
  "css/site.css",
  "js/firmware.js",
  "js/flasher.js",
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

const WHITELIST_SET = new Set(PRODUCTION_WHITELIST);

export const VIMER_HEADERS = Object.freeze({
  CSP: "default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self'; font-src 'self'; connect-src 'none'; object-src 'none'; base-uri 'self'; form-action 'none'; frame-ancestors 'none'",
  PERMISSIONS_POLICY: "serial=(self), camera=(), microphone=(), geolocation=()",
  X_CONTENT_TYPE_OPTIONS: "nosniff",
  REFERRER_POLICY: "no-referrer",
});

const MIME_MAP = Object.freeze({
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".mjs": "text/javascript; charset=utf-8",
  ".svg": "image/svg+xml",
  ".txt": "text/plain; charset=utf-8",
});

function buildSecurityHeaders(relPath) {
  const headers = {
    "Content-Security-Policy": VIMER_HEADERS.CSP,
    "Permissions-Policy": VIMER_HEADERS.PERMISSIONS_POLICY,
    "X-Content-Type-Options": VIMER_HEADERS.X_CONTENT_TYPE_OPTIONS,
    "Referrer-Policy": VIMER_HEADERS.REFERRER_POLICY,
  };
  if (relPath === "index.html") {
    headers["Cache-Control"] = "no-cache, must-revalidate";
  } else if (/^(css|js|vendor)\//.test(relPath)) {
    headers["Cache-Control"] = "public, max-age=3600, must-revalidate";
  }
  return headers;
}

export function ensureLocalTlsCert(certDir = CERT_DIR) {
  fs.mkdirSync(certDir, { recursive: true });
  const keyPath = path.join(certDir, "localhost.key.pem");
  const certPath = path.join(certDir, "localhost.cert.pem");
  if (fs.existsSync(keyPath) && fs.existsSync(certPath)) {
    return { keyPath, certPath, generated: false };
  }

  const res = spawnSync(
    "openssl",
    [
      "req",
      "-x509",
      "-newkey",
      "rsa:2048",
      "-sha256",
      "-days",
      "365",
      "-nodes",
      "-keyout",
      keyPath,
      "-out",
      certPath,
      "-subj",
      "/CN=localhost",
      "-addext",
      "subjectAltName=DNS:localhost,DNS:vimer.local,IP:127.0.0.1",
    ],
    { encoding: "utf8", windowsHide: true }
  );
  if (res.status !== 0) {
    throw new Error(`Failed to generate local HTTPS certificate via openssl: ${res.stderr || res.error?.message}`);
  }
  return { keyPath, certPath, generated: true };
}

export function createLocalProdServers({
  host = "127.0.0.1",
  httpPort = 8080,
  httpsPort = 8443,
  websiteRoot = WEBSITE_ROOT,
  certDir = CERT_DIR,
} = {}) {
  const { keyPath, certPath } = ensureLocalTlsCert(certDir);
  const tlsOptions = {
    key: fs.readFileSync(keyPath),
    cert: fs.readFileSync(certPath),
  };

  let boundHttpsPort = httpsPort;

  const httpsServer = https.createServer(tlsOptions, (req, res) => {
    const method = (req.method || "GET").toUpperCase();
    if (method !== "GET" && method !== "HEAD") {
      res.writeHead(405, {
        Allow: "GET, HEAD",
        "Content-Type": "text/plain; charset=utf-8",
        ...buildSecurityHeaders(""),
      });
      res.end("Method Not Allowed");
      return;
    }

    let pathname = "/";
    try {
      const parsed = new URL(req.url || "/", `https://localhost:${boundHttpsPort}`);
      pathname = decodeURIComponent(parsed.pathname);
    } catch {
      res.writeHead(400, { "Content-Type": "text/plain; charset=utf-8" });
      res.end("Bad Request");
      return;
    }

    // Block hidden dotfiles and traversal identically to nginx `location ~ /\.`
    if (pathname.includes("..") || pathname.includes("\\") || /\/\./.test(pathname)) {
      res.writeHead(404, {
        "Content-Type": "text/plain; charset=utf-8",
        ...buildSecurityHeaders(""),
      });
      res.end("Not Found");
      return;
    }

    const relPath = pathname === "/" ? "index.html" : pathname.replace(/^\/+/, "");
    if (!WHITELIST_SET.has(relPath)) {
      res.writeHead(404, {
        "Content-Type": "text/plain; charset=utf-8",
        ...buildSecurityHeaders(""),
      });
      res.end("Not Found");
      return;
    }

    const absPath = path.resolve(websiteRoot, relPath);
    if (!absPath.startsWith(websiteRoot) || !fs.existsSync(absPath) || !fs.statSync(absPath).isFile()) {
      res.writeHead(404, {
        "Content-Type": "text/plain; charset=utf-8",
        ...buildSecurityHeaders(""),
      });
      res.end("Not Found");
      return;
    }

    const ext = path.extname(relPath).toLowerCase();
    const contentType = MIME_MAP[ext] || (relPath.endsWith("LICENSE") ? "text/plain; charset=utf-8" : "application/octet-stream");
    const stat = fs.statSync(absPath);
    res.writeHead(200, {
      "Content-Type": contentType,
      "Content-Length": String(stat.size),
      ...buildSecurityHeaders(relPath),
    });

    if (method === "HEAD") {
      res.end();
      return;
    }
    fs.createReadStream(absPath).pipe(res);
  });

  const httpServer = http.createServer((req, res) => {
    const reqUrl = req.url || "/";
    const hostHeader = (req.headers.host || "localhost").split(":")[0];
    const location = `https://${hostHeader}:${boundHttpsPort}${reqUrl}`;
    res.writeHead(301, {
      Location: location,
      "Content-Type": "text/plain; charset=utf-8",
    });
    res.end(`Moved Permanently -> ${location}\n`);
  });

  async function start() {
    await new Promise((resolve, reject) => {
      httpsServer.once("error", reject);
      httpsServer.listen(httpsPort, host, () => {
        httpsServer.off("error", reject);
        const addr = httpsServer.address();
        boundHttpsPort = addr.port;
        resolve();
      });
    });

    await new Promise((resolve, reject) => {
      httpServer.once("error", reject);
      httpServer.listen(httpPort, host, () => {
        httpServer.off("error", reject);
        resolve();
      });
    });

    const boundHttpPort = httpServer.address().port;
    return {
      host,
      httpPort: boundHttpPort,
      httpsPort: boundHttpsPort,
      httpUrl: `http://localhost:${boundHttpPort}`,
      httpsUrl: `https://localhost:${boundHttpsPort}`,
      certPath,
      keyPath,
      whitelistCount: PRODUCTION_WHITELIST.length,
    };
  }

  async function stop() {
    await Promise.all([
      new Promise((resolve) => httpsServer.close(() => resolve())),
      new Promise((resolve) => httpServer.close(() => resolve())),
    ]);
  }

  return { httpServer, httpsServer, start, stop };
}

function parseCliArgs(argv) {
  const opts = { host: "127.0.0.1", httpPort: 8080, httpsPort: 8443, stateFile: null };
  for (const arg of argv) {
    if (arg.startsWith("--host=")) opts.host = arg.slice(7);
    else if (arg.startsWith("--http-port=")) opts.httpPort = Number(arg.slice(12));
    else if (arg.startsWith("--https-port=")) opts.httpsPort = Number(arg.slice(13));
    else if (arg.startsWith("--state-file=")) opts.stateFile = arg.slice(13);
  }
  return opts;
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(fileURLToPath(import.meta.url))) {
  const opts = parseCliArgs(process.argv.slice(2));
  const srv = createLocalProdServers(opts);
  srv
    .start()
    .then((info) => {
      if (opts.stateFile) {
        fs.mkdirSync(path.dirname(opts.stateFile), { recursive: true });
        fs.writeFileSync(
          opts.stateFile,
          JSON.stringify({ pid: process.pid, startedAt: new Date().toISOString(), ...info }, null, 2) + "\n",
          "utf8"
        );
      }
      console.log(
        `[local-prod] Listening HTTPS=${info.httpsUrl}/ HTTP(301)=${info.httpUrl}/ (whitelist=${info.whitelistCount} files)`
      );
      const shutdown = async () => {
        await srv.stop();
        if (opts.stateFile && fs.existsSync(opts.stateFile)) {
          try {
            const cur = JSON.parse(fs.readFileSync(opts.stateFile, "utf8"));
            if (cur.pid === process.pid) fs.rmSync(opts.stateFile, { force: true });
          } catch {}
        }
        process.exit(0);
      };
      process.on("SIGINT", shutdown);
      process.on("SIGTERM", shutdown);
    })
    .catch((err) => {
      console.error("[local-prod] Failed to start:", err.message);
      process.exit(1);
    });
}
