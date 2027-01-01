<!-- product-description:en:start -->
# CyberTerm

**A character terminal for the modern age.**

An independent physical terminal that connects you to computing resources elsewhere. Access machines over USB or wireless networks, with a focus on character-based interaction.

- Available in two Waveshare 4.2-inch reflective display variants—monochrome and tri-color—both providing a 50 × 18 character terminal with local scrollback.
- Supports BLE Bluetooth keyboards and USB serial keyboard input from a connected computer.
- Use USB TTY locally or run up to four SSH sessions over Wi-Fi. Vi-style navigation controls local pages. In a live terminal, keystrokes go to the host. Press F12 to open the local menu.

CyberTerm is a tribute to the history of computing—to the pioneers, leaders, and engineers who shaped the computer age, and to the enduring design ideas created across hardware and software. It was not built to be a productivity tool, nor does it set out to solve a commercial efficiency problem. It is a real engineering project, and an exploration of computing history, classic design principles, and their continuing vitality in the age of AI.
<!-- product-description:en:end -->

<p align="center">
  <a href="README.zh-CN.md">简体中文</a> | English · <a href="https://vimer.top/en/">Website &amp; Web Flasher (vimer.top)</a> · <a href="docs/product/README.md">Canonical Product Copy</a>
</p>

<p align="center">
  <img src="TheHolyGrail/X4和CyberTerm.jpg" alt="CyberTerm in a real-world setup" width="800">
</p>

> **V2.7 is the current [release](build/README.md).** On the [V3.0 development branch](docs/V3.0/README.md), press F12 then `:b` to list buffers. Use `:b#` or `:b #` to return. Shell `~` now maps to `/home` on SD. Use `/connections/work` for a saved group. External GPIO, UART and I²C nodes are available only in offline tests.

## Hardware

CyberTerm supports two Waveshare ESP32-S3 display platforms.

### Monochrome edition

<p align="center">
  <img src="TheHolyGrail/两个串口终端.webp" alt="CyberTerm monochrome hardware" width="700">
</p>

**Waveshare ESP32-S3-RLCD-4.2**

- 4.2-inch monochrome reflective LCD
- ESP32-S3 microcontroller
- Bluetooth HID keyboard input
- USB CDC connectivity
- Wi-Fi networking

### Three-color edition

<p align="center">
  <img src="TheHolyGrail/三色屏到货.webp" alt="CyberTerm three-color display hardware" width="700">
</p>

**Waveshare ESP32-S3-Touch-RLCD-4.2C**

- 4.2-inch three-color reflective LCD
- ESP32-S3 microcontroller
- Bluetooth HID keyboard input
- USB CDC connectivity
- Wi-Fi networking

The three-color board has touch-capable hardware, but touch interaction is not currently implemented. Keyboard operation remains the primary interaction model.

### One codebase, dedicated builds

Both boards share the same application source, command system, interaction model, and reusable services. Each board is built separately with its own hardware configuration. This keeps hardware-specific behavior at the build and driver boundaries instead of spreading board checks throughout the application.

## What it does

### A compact terminal environment

<p align="center">
  <img src="TheHolyGrail/四个菜单.webp" alt="CyberTerm main menu" width="700">
</p>

- Local terminal access through USB CDC
- Remote Linux access over Wi-Fi and SSH
- Up to four concurrent SSH sessions
- Bluetooth HID and USB-connected PC keyboard input
- Built-in local command environment
- Unified virtual filesystem
- Built-in bilingual help and offline manual pages

### Two distinct interaction environments

<p align="center">
  <img src="TheHolyGrail/四个菜单2.webp" alt="CyberTerm interaction interface" width="700">
</p>

**Vi Mode** is a screen-oriented environment inspired by Vim's interaction ideas. It provides keyboard navigation, buffer-based pages, a command line, and context-aware help.

**Local Shell** is a terminal-oriented command environment. It provides direct command execution, command history, Tab completion, help and manual pages, and interactive operations such as password management.

The two environments share underlying capabilities while keeping their command languages, output behavior, and interaction boundaries distinct. Local Shell output is designed to remain consistent between the device display and an attached PC terminal.

### Remote SSH

<p align="center">
  <img src="TheHolyGrail/SSH远程主机.webp" alt="CyberTerm connected to a remote Linux host" width="800">
</p>

Connect to remote Linux systems over Wi-Fi, manage connection profiles, use multiple concurrent sessions, and work with SSH keys. CyberTerm aims to be a practical interface to existing computers and servers—not a replacement for them.

### Unified virtual filesystem

CyberTerm uses one virtual namespace to organize local resources. Examples include:

- `/connections` — saved connection entries
- `/dev` — device interfaces
- `/proc` — system information
- `/mnt/sd` — SD card storage

### Everyday usability

- Context-aware Tab completion for commands and paths
- Bilingual built-in help and offline manuals
- Command history
- Encrypted `.ctbak` backups and restoration

## Design philosophy

CyberTerm is not intended to reproduce an entire historical Unix system or to accumulate features for their own sake.

| Principle | Meaning |
|---|---|
| Simple Primitives. Infinite Possibilities. | Build useful capabilities from a small set of reliable primitives. |
| Think in Vim. | Inherit useful interaction ideas, not unnecessary complexity. |
| One Namespace. One Mental Model. | Keep resource access and user understanding consistent. |
| A Terminal First. Intelligence When Needed. | Preserve the terminal's essential purpose. |
| Understand Before Adapting. | Understand a problem before changing the design. |

Many of CyberTerm's design decisions emerged from practical development and use. Older ideas are valuable here not as nostalgia, but because they continue to solve real problems.

## Version and project status

The [V3.0 development branch](docs/V3.0/README.md) identifies its test firmware as V3.0. V2.7 remains the official release. Check the build commit together with the version. The [release table](build/README.md) lists official downloads, board-specific sizes and SHA-256 checksums. [Hardware verification](docs/V3.0/V3.0-实机待验清单.md) is pending on both boards.

Useful project references:

- [Website & Local Web Serial Flasher (`vimer.top`)](website/README.md)
- [Architecture and Design Principles](docs/architecture/架构思想与设计准则.md)
- [Hardware Documentation](docs/hardware/README.md)
- [User Guide](docs/独立联网终端.md)
- [Firmware Build and Flash Tools](CyberTerm/tools/README.md)

## Getting started

CyberTerm is an embedded firmware project. The supported development workflow uses Windows x64 and PowerShell 7, with the toolchain and dependencies prepared by the project scripts.

From the repository root:

```powershell
.\cyberterm.ps1 Init -BuildOnly
.\cyberterm.ps1 Build -Board Mono -DefaultFeatures
.\cyberterm.ps1 Build -Board 4.2C -DefaultFeatures
```

Read the [hardware and partition documentation](docs/hardware/README.md) before flashing. Select the firmware for the exact board; never cross-flash the monochrome and three-color targets.

For local website development and production-like HTTPS testing of the Web Serial flasher (Node.js `>= 20`, zero runtime dependencies):

```bash
cd website
npm run build
npm run test:all
```

For the full setup and contribution workflow, see [CONTRIBUTING.md](CONTRIBUTING.md).

## Repository map

| Path | Purpose |
|---|---|
| `CyberTerm/firmware/` | ESP32-S3 firmware source |
| `CyberTerm/tests/` | Automated and integration tests |
| `CyberTerm/tools/` | Build, flash, and development tools |
| `CyberTerm/host/` | Linux host integration |
| `website/` | `vimer.top` bilingual static site, Web Serial flasher, local HTTPS test harness, and deployment scripts |
| `docs/product/` | Canonical bilingual product description sources and synchronization rules |
| `build/` | Published firmware artifacts and release resource table |
| `docs/` | Product, design, architecture, and user documentation |
| `TheHolyGrail/` | Device and display photographs |
| `skills/` | AI-assisted development workflows |

## Contributing

CyberTerm is an ongoing engineering project. Bug reports, technical discussion, and contributions are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) before making changes.

## License

See the repository's license and third-party notices for applicable licensing information.

---

<p align="center">
  <strong>Simple Primitives. Infinite Possibilities.</strong>
  <br>
  Built with curiosity, engineering discipline, and respect for ideas that stand the test of time.
</p>
