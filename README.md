<!-- product-description:en:start -->
# CyberTerm

**A character terminal for the modern age.**

An independent physical terminal that connects you to computing resources elsewhere. Access machines over USB or wireless networks, with a focus on character-based interaction.

- Available in two Waveshare 4.2-inch reflective display variants—monochrome and tri-color—both providing a 50 × 18 character terminal with local scrollback.
- Supports BLE Bluetooth keyboards and USB serial keyboard input from a connected computer.
- Independent local USB TTY and multiple Wi-Fi SSH sessions, with a consistent Vi-style interaction model throughout.

CyberTerm is a tribute to the history of computing—to the pioneers, leaders, and engineers who shaped the computer age, and to the enduring design ideas created across hardware and software. It was not built to be a productivity tool, nor does it set out to solve a commercial efficiency problem. It is a real engineering project, and an exploration of computing history, classic design principles, and their continuing vitality in the age of AI.
<!-- product-description:en:end -->

> English | [简体中文](README.zh-CN.md) · [Canonical Product Copy](docs/product/README.md) · [Website & Web Flasher (`vimer.top`)](website/README.md)

---

## Technical Overview & Documentation

- **[Contributing & First-Time Setup](CONTRIBUTING.md)** · **[Firmware Releases & Size Table](build/README.md)** · **[Changelog](docs/CHANGELOG.md)** · **[User Guide (ZH)](docs/独立联网终端.md)**
- **Branch Scope**: The `website` branch develops and verifies the pure-static `vimer.top` website and ESP32-S3 Web Serial firmware flasher (see [`website/README.md`](website/README.md)). Firmware development continues on `main` (currently V2.2 source with V2.1 paired monochrome/tri-color release binaries; note that tri-color touch hardware is intentionally not enabled in V2.2—operation is keyboard-only).

### Quick Start

- **Website & Local Production-like HTTPS Testing** (Node.js `>= 20`, zero runtime dependencies):
  ```bash
  cd website
  npm run test:all      # Run unit, mock, static audit, product-copy consistency, deploy simulation, and Chrome/Edge E2E
  npm run local:start   # Start local production-like HTTPS server at https://localhost:8443/
  npm run local:stop    # Stop local server
  ```
- **Firmware Build (Windows x64 + PowerShell 7 + Python 3.12)**:
  ```powershell
  .\cyberterm.ps1 Init
  .\cyberterm.ps1 Build
  .\cyberterm.ps1 Test
  ```
  See [Windows Setup Guide](skills/cyberterm/references/windows-setup.md) and [Tooling README](CyberTerm/tools/README.md) for details.

### Repository Navigation

| Path | Role |
|---|---|
| [docs/product](docs/product/README.md) | Canonical bilingual product description sources and synchronization rules |
| [website](website/README.md) | `vimer.top` bilingual static site, Web Serial flasher, local HTTPS test harness, and deployment scripts |
| [docs](docs/README.md) | Architecture, design specifications, roadmap, and verification records |
| [CyberTerm](CyberTerm/README.md) | ESP32-S3 firmware source, keyboard probes, host login config, and build/test tooling |
| [RDK-X5-RLCD-Terminal](RDK-X5-RLCD-Terminal/README.md) | Early RDK X5 prototype source, hardware reports, and benchmark data |
| [build](build/README.md) | Reviewed application binaries and cross-version resource comparison table |
| `.cyberterm/` | Git-ignored local workspace for downloads, caches, build artifacts, logs, and private evidence |
| `cyberterm.ps1`, `rlcd*.ps1`, `skills/` | Workstation entry scripts and CyberTerm engineering skills |

Local private data and build caches are excluded by [.gitignore](.gitignore). Clean only `.cyberterm/build/` when clearing build outputs; never remove private captures or verified SSH host records stored under `.cyberterm/`.
