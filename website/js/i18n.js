/**
 * CyberTerm Website — Lightweight UI localization (zh-CN / en).
 *
 * Zero external framework, zero network requests.
 * Product description copy is NEVER duplicated here — it is imported exclusively from
 * ./product-copy.js (auto-generated from docs/product/DESCRIPTION.{zh-CN,en}.md).
 */

import { OrchestratorState } from "./core/orchestrator.js";

const STORAGE_KEY = "cyberterm-lang";
export const SUPPORTED_LANGS = Object.freeze(["zh-CN", "en"]);

export function normalizeLang(raw) {
  if (!raw) return "zh-CN";
  const lower = String(raw).trim().toLowerCase();
  if (lower === "en" || lower.startsWith("en-")) return "en";
  return "zh-CN";
}

export function resolveInitialLang(locationObj = globalThis.location, storageObj = null, docLang = "") {
  try {
    const search = locationObj && typeof locationObj.search === "string" ? locationObj.search : "";
    if (search) {
      const params = new URLSearchParams(search);
      const q = params.get("lang");
      if (q) return normalizeLang(q);
    }
    const pathname = locationObj && typeof locationObj.pathname === "string" ? locationObj.pathname : "";
    if (/^\/en(\/|$)/i.test(pathname)) return "en";
  } catch (_) {}

  if (docLang) {
    return normalizeLang(docLang);
  }

  try {
    const store = storageObj || (typeof globalThis.localStorage !== "undefined" ? globalThis.localStorage : null);
    const saved = store ? store.getItem(STORAGE_KEY) : null;
    if (saved) return normalizeLang(saved);
  } catch (_) {}

  return "zh-CN";
}

export function persistLang(lang, storageObj = null) {
  try {
    const store = storageObj || (typeof globalThis.localStorage !== "undefined" ? globalThis.localStorage : null);
    if (store) store.setItem(STORAGE_KEY, normalizeLang(lang));
  } catch (_) {}
}

export const UI_STRINGS = Object.freeze({
  "zh-CN": Object.freeze({
    pageTitle: "CyberTerm — 现代字符终端",
    navHardware: "真实硬件",
    navFlash: "固件烧录",
    navGuide: "说明与恢复",
    heroEyebrow: "STANDALONE CHARACTER TERMINAL · ESP32-S3 · 4.2\" RLCD",
    factsAriaLabel: "核心能力",
    heroCtaFlash: "进入本地固件烧录",
    heroCtaHardware: "查看硬件实拍",
    figHeroLabel: "4.2\" RLCD · LAUNCHER",
    figHeroAlt: "CyberTerm 4.2 英寸反射式液晶屏实拍，显示本地终端、远程 SSH、本地命令行与系统设置菜单",
    figHeroCaption: "图为旧版菜单。V3.0 首页每页 8 个图标，Ctrl+f / Ctrl+b 翻页，Ctrl+d / Ctrl+u 移动半页。",
    specStripAria: "硬件摘要规格",
    specDisplayDt: "DISPLAY",
    specDisplayDd: "4.2\" RLCD · 50 × 18 字符 · 1000 行回看",
    specInputDt: "INPUT",
    specInputDd: "BLE 键盘 · USB 串口键盘 · 4.2C 菜单触控",
    specSessionDt: "SESSIONS",
    specSessionDd: "USB TTY · 本地 Shell · 最多 4 路 SSH",
    manifestoLabel: "项目缘起与立场",
    hardwareTitle: "真实硬件与运行实拍",
    hardwareLead: "所有展示均为真实开发板与日常工程环境实拍，呈现反射式屏幕在自然光下的清晰字符可读性与独立终端形态。",
    figDualTag: "MONO + 4.2C",
    figDualAlt: "CyberTerm 黑白屏（左）与微雪三色屏 4.2C（右）实物硬件并排对比",
    figDualTitle: "黑白屏与三色屏双硬件形态",
    figDualCaption: "左侧为 Mono 黑白屏，右侧为 4.2C 三色屏。V3.0 两板均支持键盘，三色屏还可点按菜单、左右滑动翻页，在子菜单右滑返回。",
    figSshTag: "WI-FI SSH · 50×18",
    figSshAlt: "CyberTerm 通过 Wi-Fi SSH 登录远程 Linux 主机的 50×18 字符终端实拍",
    figSshTitle: "独立 Wi-Fi SSH 远程会话",
    figSshCaption: "50 × 18 字符栅格直接接入 Linux 主机，保留标准 VT100 输出、反白状态栏与块状光标。",
    figFieldTag: "FIELD / SERVER",
    figFieldAlt: "手持 CyberTerm 在机架服务器前运行的中文主菜单界面",
    figFieldTitle: "便携直连与桌面/机房现场",
    figFieldCaption: "单手可持的独立物理终端，USB 一线接入主机或经 Wi-Fi 维护远端服务器。",
    flashTitle: "V3.0 固件下载与本地烧录",
    flashNote: "通过浏览器 Web Serial API 在本机直接完成自动进入下载模式、芯片与分区核验、0x10000 应用写入、设备端 MD5 校验及自动重启；固件绝不上传服务器。",
    workbenchTitle: "CYBERTERM FLASH WORKBENCH",
    workbenchBadgesAria: "烧录安全约束",
    boardLegend: "选择目标硬件型号",
    actionLegend: "连接设备并选择本地应用固件",
    telemetryTitle: "SESSION TELEMETRY · 实时状态",
    boardMonoTitle: "ESP32-S3-RLCD-4.2 黑白屏",
    boardMonoDesc: "V2.6 起使用 4 MiB app0，仅选 Mono 固件",
    boardTriTitle: "ESP32-S3-Touch-RLCD-4.2C 三色屏",
    boardTriDesc: "V2.6 起使用 4 MiB app0，仅选 4.2C 固件",
    scopeLabel: "写入安全边界",
    scopeBody: "仅写入对应型号的 0x10000 独立应用分区，自动保留 Wi-Fi/SSH 等 NVS 配置，不擦除引导程序与分区表。两板固件不可混刷。V2.6 起须使用统一分区，旧固件仅适用对应旧布局。网页不迁移分区。",
    noscriptNotice: "当前浏览器已禁用 JavaScript。您仍可完整阅读项目介绍、浏览硬件实拍与下方恢复说明；如需使用浏览器本地烧录，请启用 JavaScript 并使用桌面端 Chrome 或 Edge。",
    unsupportedSub: "您仍可完整阅读本页介绍与下方使用说明。如需烧录固件，请在桌面端 HTTPS（或本机 localhost）环境中打开 Chrome、Edge 等支持 Web Serial API 的浏览器，或使用仓库自带的命令行工具 .\\cyberterm.ps1 FlashDirect。",
    btnConnect: "1. 连接设备",
    btnFile: "2. 选择本地固件（.bin）",
    btnStart: "3. 开始烧录",
    reauthTitle: "请确认下载端口以继续",
    reauthLead: "设备已自动切换到固件升级模式（无需按任何物理按键）。首次在此网站升级时，浏览器需要您再授权一次新出现的下载串口。",
    btnAuthorizeRom: "继续选择下载端口",
    dtBoard: "目标型号",
    dtDevice: "设备状态",
    dtFile: "固件文件",
    fileNotSelected: "未选择",
    fileInvalid: "未通过校验",
    fileFallbackName: "已选文件",
    confirmTitle: "确认写入应用固件",
    confirmLead: "设备身份与分区表已核验通过。点击确认后将把新固件写入应用分区（0x10000），完成后自动校验完整性并重启设备。",
    confirmDtBoard: "目标型号",
    confirmDtMac: "设备标识",
    confirmDtFile: "本地文件",
    confirmDtSha: "固件摘要",
    confirmDtRange: "写入范围",
    confirmRangeVal: "0x10000（仅写应用区，保留 NVS，不整片擦除）",
    confirmDtSafety: "安全提醒",
    confirmSafetyVal: "写入期间请勿拔出 USB 数据线或关闭页面。",
    confirmAckDefault: "我已核对实物型号与所选固件一致，且了解写入中断时的手工恢复步骤。",
    btnConfirmWrite: "确认写入固件",
    btnConfirmCancel: "取消",
    progressInFlight: "进行中",
    techSummary: "技术细节与诊断日志（开发者 / 维护者）",
    metaDtState: "当前阶段",
    metaDtDevice: "设备身份与分区",
    metaDtVerify: "设备端校验摘要",
    metaDtLib: "本地烧录库",
    metaLibVal: "esptool-js 0.8.0（本地同源按需加载，Apache-2.0）",
    logHead: "本次操作日志（仅内存保留，最多 200 行）",
    btnCopyLog: "复制脱敏日志",
    btnCopyOk: "已复制",
    btnCopyFail: "复制失败",
    faqTitle: "使用说明与恢复",
    guideSummary: "常规升级只需连接 USB 并按页面三步操作；若遇串口占用、首次二次授权或意外断线，可按右侧条目快速排查与恢复。",
    quickRecoveryTitle: "MANUAL RECOVERY · 手工进下载模式",
    quickRecoveryBody: "保持 USB 数据线连接 → 按住板载 BOOT 键不放 → 短按一次 RESET 复位键 → 松开 BOOT 键，随后直接点击“1. 连接设备”。引导程序与 NVS 不会被擦除。",
    faq1Q: "连接前需要准备什么？",
    faq1A1: "使用可传输数据的 USB 线将 CyberTerm 直连电脑（部分充电线无数据通路）。",
    faq1A2: "提前关闭 PuTTY、Tera Term、Arduino 串口监视器等占用同一串口的程序。",
    faq1A3: "如果屏幕处于 SSH 或编辑器中，请先保存并正常退出会话。",
    faq2Q: "支持哪些浏览器与平台？",
    faq2A: "项目介绍在桌面端与手机端浏览器均可正常阅读。本地固件烧录依赖 Web Serial API，需在 HTTPS（或本机 localhost）下使用桌面端 Chrome、Edge 或其他已支持该接口的 Chromium 内核浏览器。手机浏览器通常不支持 Web Serial，不承诺移动端烧录。",
    faq3Q: "为什么首次升级时浏览器会弹出两次串口选择框？",
    faq3A: "CyberTerm 正常运行时与进入固件升级模式后对外呈现不同的 USB 设备身份。网站会自动帮您把运行中的设备切换进升级模式（无需按任何物理键）；首次在当前站点访问时，浏览器安全策略会要求您再确认一次新出现的升级端口，之后同站点再次升级通常可直接自动连接。",
    faq4Q: "如何确认板型与本地固件文件匹配？",
    faq4A: "黑白屏（ESP32-S3-RLCD-4.2）与三色屏（ESP32-S3-Touch-RLCD-4.2C）硬件驱动与固件独立编译、严禁混刷。工具会在写入前自动校验固件头、嵌入式 CTFW1 板型标识、完整性摘要、目标板型清单，以及芯片 MAC 地址和 0x8000 分区表，任何不匹配都会立即阻止写入。",
    faq5Q: "自动进入升级模式失败或写入意外中断如何恢复？",
    faq5A1: "手工进入下载模式：保持 USB 连接，按住板上 BOOT 键不放，短按一次复位/重新上电后松开 BOOT 键；随后在页面点击“1. 连接设备”选择新出现的串口即可直接核验与烧写。",
    faq5A2: "中断后恢复：若写入中途断线或断电，应用分区可能不完整，但引导程序、分区表与 NVS 均未被擦除。手工进入下载模式后重新写入已核验的正式 .bin 固件即可恢复。",
    faq5A3: "命令行离线恢复：也可在仓库根目录运行 .\\cyberterm.ps1 FlashDirect -Port COMx 恢复（仅写 0x10000，切勿写到 0x0）。",
    initialDeviceStatus: "未连接",
    initialMetaDevice: "尚未连接",
    initialMetaVerify: "尚未执行",
    initialLogOutput: "尚无操作记录。",
    boardVerifiedSuffix: "（仅限 Mono 固件，需核验实际分区）",
    boardPendingSuffix: "（仅限 4.2C 固件，需核验实际分区）",
    fileReadErrorTitle: "读取本地固件文件失败",
    fileReadErrorDetail: "请重试选择 .bin 文件。",
    footerTagline: "一台属于现代时代的字符终端",
    footerLicense: "开源硬件实践 · 本地烧录库 Apache-2.0",
  }),
  en: Object.freeze({
    pageTitle: "CyberTerm — A Character Terminal for the Modern Age",
    navHardware: "Hardware",
    navFlash: "Web Flasher",
    navGuide: "Guide",
    heroEyebrow: "STANDALONE CHARACTER TERMINAL · ESP32-S3 · 4.2\" RLCD",
    factsAriaLabel: "Core capabilities",
    heroCtaFlash: "Open Local Flasher",
    heroCtaHardware: "View Real Hardware",
    figHeroLabel: "4.2\" RLCD · LAUNCHER",
    figHeroAlt: "Close-up of the CyberTerm 4.2-inch reflective LCD showing Local TTY, Remote SSH, Local Shell, and Settings",
    figHeroCaption: "Earlier menu shown. V3.0 places eight icons per page. Use Ctrl+f / Ctrl+b for full pages and Ctrl+d / Ctrl+u for half pages.",
    specStripAria: "Hardware summary specifications",
    specDisplayDt: "DISPLAY",
    specDisplayDd: "4.2\" RLCD · 50 × 18 Grid · 1000-Line Scrollback",
    specInputDt: "INPUT",
    specInputDd: "BLE and USB serial keyboards · 4.2C touch menus",
    specSessionDt: "SESSIONS",
    specSessionDd: "USB TTY · Local Shell · Up to 4 SSH sessions",
    manifestoLabel: "Origin & Ethos",
    hardwareTitle: "Real Hardware in Action",
    hardwareLead: "Every photograph shows genuine CyberTerm boards running in real engineering environments—clear reflective typography under ambient light, built as a self-contained physical terminal.",
    figDualTag: "MONO + 4.2C",
    figDualAlt: "Side-by-side comparison of CyberTerm monochrome 4.2-inch board (left) and tri-color 4.2C hardware (right)",
    figDualTitle: "Monochrome & Tri-Color Variants",
    figDualCaption: "Mono (left) and 4.2C (right) both support keyboards. On 4.2C with V3.0, tap menu items, swipe between home pages or swipe right to go back in a submenu.",
    figSshTag: "WI-FI SSH · 50×18",
    figSshAlt: "CyberTerm connected to a remote Linux host over Wi-Fi SSH on the 50×18 reflective display",
    figSshTitle: "Standalone Wi-Fi SSH Terminal",
    figSshCaption: "A 50 × 18 VT100 character grid connected directly to a remote Linux host with status bar and block cursor.",
    figFieldTag: "FIELD / SERVER",
    figFieldAlt: "Handheld CyberTerm unit running in front of a rackmount server",
    figFieldTitle: "Desk & Server Room Ready",
    figFieldCaption: "Compact handheld form factor—connect over USB for a local TTY or manage remote servers over Wi-Fi.",
    flashTitle: "V3.0 downloads and local flashing",
    flashNote: "Automatic bootloader entry, chip and partition verification, 0x10000 application flashing, on-device MD5 verification, and reboot—all executed locally via Web Serial. Firmware files are never uploaded.",
    workbenchTitle: "CYBERTERM FLASH WORKBENCH",
    workbenchBadgesAria: "Flashing safety constraints",
    boardLegend: "Select Target Hardware",
    actionLegend: "Connect Device & Select Firmware",
    telemetryTitle: "SESSION TELEMETRY",
    boardMonoTitle: "ESP32-S3-RLCD-4.2 (Monochrome)",
    boardMonoDesc: "V2.6+ uses 4 MiB app0. Select Mono firmware only.",
    boardTriTitle: "ESP32-S3-Touch-RLCD-4.2C (Tri-color)",
    boardTriDesc: "V2.6+ uses 4 MiB app0. Select 4.2C firmware only.",
    scopeLabel: "Safety Boundary",
    scopeBody: "Writes only the standalone application partition at 0x10000. Preserves Wi-Fi/SSH NVS settings and never erases the bootloader or partition table. Use the firmware for your board. V2.6 and later require the unified layout. Earlier versions require the matching legacy layout. This tool cannot migrate partitions.",
    noscriptNotice: "JavaScript is currently disabled in your browser. You can still read the project introduction, view real hardware photos, and follow the recovery guide below; to flash firmware locally, enable JavaScript in desktop Chrome or Edge.",
    unsupportedSub: "You can still read the project introduction and recovery guide below. To flash firmware in the browser, use desktop Chrome or Edge over HTTPS (or localhost) with Web Serial support, or use the repository CLI tool .\\cyberterm.ps1 FlashDirect.",
    btnConnect: "1. Connect Device",
    btnFile: "2. Select Local Firmware (.bin)",
    btnStart: "3. Start Flashing",
    reauthTitle: "Authorize Download Port to Continue",
    reauthLead: "The device has automatically switched into firmware download mode (no physical buttons needed). On your first visit to this origin, your browser asks you to authorize the newly enumerated download port once.",
    btnAuthorizeRom: "Select Download Port",
    dtBoard: "Target Model",
    dtDevice: "Device Status",
    dtFile: "Firmware File",
    fileNotSelected: "Not selected",
    fileInvalid: "Validation failed",
    fileFallbackName: "Selected file",
    confirmTitle: "Confirm Firmware Write",
    confirmLead: "Device identity and partition table verified. Confirming writes the image to the application partition (0x10000), verifies integrity on-device, and reboots automatically.",
    confirmDtBoard: "Target Model",
    confirmDtMac: "Device MAC",
    confirmDtFile: "Local File",
    confirmDtSha: "SHA-256",
    confirmDtRange: "Write Range",
    confirmRangeVal: "0x10000 (application partition only; preserves NVS; no full-chip erase)",
    confirmDtSafety: "Safety Notice",
    confirmSafetyVal: "Do not unplug the USB cable or close this tab while writing.",
    confirmAckDefault: "I have verified that the physical hardware matches the selected firmware and understand the manual recovery steps.",
    btnConfirmWrite: "Confirm & Flash",
    btnConfirmCancel: "Cancel",
    progressInFlight: "In progress",
    techSummary: "Technical Details & Diagnostic Log (Developers)",
    metaDtState: "Current State",
    metaDtDevice: "Device & Partition",
    metaDtVerify: "On-Device Verification",
    metaDtLib: "Local Flash Library",
    metaLibVal: "esptool-js 0.8.0 (same-origin lazy loaded, Apache-2.0)",
    logHead: "Session Log (in-memory only, max 200 lines)",
    btnCopyLog: "Copy Sanitized Log",
    btnCopyOk: "Copied",
    btnCopyFail: "Copy failed",
    faqTitle: "Guide & Recovery",
    guideSummary: "Standard updates only require plugging in USB and following the three workbench steps. Expand any item on the right for browser details, board checks, or recovery steps.",
    quickRecoveryTitle: "MANUAL RECOVERY · DOWNLOAD MODE",
    quickRecoveryBody: "Keep USB connected -> hold BOOT -> briefly press RESET -> release BOOT, then click '1. Connect Device'. The bootloader and NVS are never erased.",
    faq1Q: "What should I prepare before connecting?",
    faq1A1: "Connect CyberTerm directly to your computer with a data-capable USB cable (charge-only cables will not enumerate).",
    faq1A2: "Close PuTTY, Tera Term, Arduino Serial Monitor, or any other program holding the same serial port.",
    faq1A3: "If the device is currently inside an active SSH session or editor, save and exit cleanly first.",
    faq2Q: "Which browsers and platforms are supported?",
    faq2A: "This page is readable on both desktop and mobile browsers. Local firmware flashing requires the Web Serial API on desktop Chrome, Edge, or compatible Chromium browsers over HTTPS (or localhost). Mobile browsers generally do not support Web Serial.",
    faq3Q: "Why does the browser show two serial port prompts on my first update?",
    faq3A: "CyberTerm presents different USB descriptors when running normally versus in ESP32-S3 ROM download mode. The page automatically switches your device into download mode (no buttons needed); on your first visit to an origin, browser security requires authorizing the download port once. Future updates on the same origin typically reconnect automatically.",
    faq4Q: "How do I ensure the firmware matches my board?",
    faq4A: "Monochrome (ESP32-S3-RLCD-4.2) and tri-color (ESP32-S3-Touch-RLCD-4.2C) builds use separate drivers and partition layouts and must never be cross-flashed. Before writing, this tool verifies the image header, embedded CTFW1 board tag, checksums, release allowlist, chip Base MAC, and 0x8000 partition table—blocking any mismatch immediately.",
    faq5Q: "How do I recover if bootloader entry fails or flashing is interrupted?",
    faq5A1: "Manual download mode: Keep USB connected, hold the BOOT button, briefly press RESET (or power-cycle), then release BOOT. Click '1. Connect Device' and pick the newly appeared download port.",
    faq5A2: "After an interrupted write: The bootloader, partition table, and NVS are never erased. Enter download mode manually and flash a verified official .bin image again.",
    faq5A3: "Offline CLI recovery: From the repository root, run .\\cyberterm.ps1 FlashDirect -Port COMx (writes 0x10000 only; never write to 0x0).",
    initialDeviceStatus: "Not connected",
    initialMetaDevice: "Not connected",
    initialMetaVerify: "Not executed",
    initialLogOutput: "No session activity yet.",
    boardVerifiedSuffix: " (Mono firmware only, partition check required)",
    boardPendingSuffix: " (4.2C firmware only, partition check required)",
    fileReadErrorTitle: "Failed to read local firmware file",
    fileReadErrorDetail: "Please select the .bin file again.",
    footerTagline: "A character terminal for the modern age",
    footerLicense: "Open Hardware Practice · Flasher Lib Apache-2.0",
  }),
});

export function describeDeviceStatus(snap, lang = "zh-CN") {
  const isEn = lang === "en";
  if (!snap.env.supported) {
    return isEn ? "Browser does not support direct USB serial connection" : "当前浏览器不支持直接连接设备";
  }
  switch (snap.state) {
    case OrchestratorState.Idle:
      return isEn ? "Not connected" : "未连接";
    case OrchestratorState.Connecting:
      return isEn ? "Waiting for device selection…" : "正在等待选择设备…";
    case OrchestratorState.DetectingMode:
      return isEn ? "Detecting current device mode…" : "正在自动识别设备运行状态…";
    case OrchestratorState.EnteringBootloader:
      return isEn ? "Entering firmware download mode automatically…" : "正在自动进入固件升级模式（无需按键）…";
    case OrchestratorState.AwaitingRomReauth:
      return isEn
        ? "In download mode — click 'Select Download Port' to continue"
        : "已进入升级模式，请点击“继续选择下载端口”";
    case OrchestratorState.VerifyingDevice:
      return isEn ? "Verifying chip identity and partition table…" : "正在核验设备身份与分区表…";
    case OrchestratorState.ReadyToFlash:
    case OrchestratorState.AwaitingConfirm:
      if (snap.romIdentity) {
        return isEn
          ? `Ready (${snap.boardProfile.displayName} · MAC ${snap.romIdentity.colonMac})`
          : `已就绪（${snap.boardProfile.displayName} · MAC ${snap.romIdentity.colonMac}）`;
      }
      return isEn ? "Ready" : "已就绪";
    case OrchestratorState.Flashing:
      return isEn ? "Writing firmware (do not unplug USB)…" : "正在写入新固件（请勿拔线）…";
    case OrchestratorState.VerifyingFlash:
      return isEn ? "Verifying on-device flash integrity…" : "正在校验固件完整性…";
    case OrchestratorState.Resetting:
      return isEn ? "Verification passed — rebooting device…" : "写入校验完成，正在重启设备…";
    case OrchestratorState.WaitingAppReconnect:
      return isEn ? "Waiting for device to reconnect…" : "正在等待设备重新连接…";
    case OrchestratorState.VerifyingApp:
      return isEn ? "Device reconnected — verifying CyberTerm startup…" : "设备已重连，正在验证 CyberTerm 启动状态…";
    case OrchestratorState.Success:
      if (snap.romIdentity) {
        return isEn
          ? `Update complete and running (MAC ${snap.romIdentity.colonMac})`
          : `升级完成并已恢复运行（MAC ${snap.romIdentity.colonMac}）`;
      }
      return isEn ? "Update complete and running" : "升级完成并已恢复运行";
    case OrchestratorState.WrittenUnconfirmed:
      return isEn
        ? "Firmware written and verified — please confirm startup on the display"
        : "固件已校验写入，请目视确认屏幕已正常启动";
    case OrchestratorState.Error:
      return isEn
        ? "Operation stopped (follow recovery steps and retry)"
        : "连接或操作已停止（可按提示恢复后重试）";
    default:
      return isEn ? "Not connected" : "未连接";
  }
}

export function getRecoveryHint(errorCode, lang = "zh-CN") {
  const isEn = lang === "en";
  switch (errorCode) {
    case "PORT_BUSY":
      return isEn
        ? "Recovery: Close PuTTY, Tera Term, Arduino IDE, or other browser tabs using this port, then click '1. Connect Device'."
        : "恢复建议：关闭 PuTTY、Tera Term、Arduino IDE 或其他正在连接设备的浏览器标签页，再点击“1. 连接设备”。";
    case "BOOTLOADER_BOUNCE":
    case "BOOTLOADER_NO_TRIGGER":
    case "ROM_TIMEOUT":
      return isEn
        ? "Recovery: Try clicking '1. Connect Device' once more. If it still does not enter download mode, hold BOOT, press RESET briefly, release BOOT, then connect."
        : "恢复建议：可先直接再点击一次“1. 连接设备”；若仍未进入升级模式，请按住设备 BOOT 键不放、短按复位键后松开 BOOT，再点“1. 连接设备”。";
    case "DISCONNECTED":
    case "WRITE_TIMEOUT":
    case "VERIFY_FAILED":
    case "HEADER_READBACK_INVALID":
    case "HEADER_VERSION_MISMATCH":
      return isEn
        ? "Recovery: Bootloader and NVS settings were not erased. Use a reliable data USB cable, hold BOOT while power-cycling to enter download mode, and flash again."
        : "恢复建议：引导程序与原配置未被擦除。请换用可靠的数据线，按住 BOOT 键重新上电进入下载模式后重新写入。";
    case "BOARD_FIRMWARE_MISMATCH":
    case "BOARD_PROFILE_UNVERIFIED":
    case "DEVICE_MISMATCH":
    case "PARTITION_MISMATCH":
      return isEn
        ? "Recovery: Verify that the selected hardware model, connected physical board, and local .bin image all match—never cross-flash different display editions."
        : "恢复建议：请核对顶部所选设备型号、实际连接的硬件与本地 .bin 固件是否一一对应，切勿混刷不同屏幕版本。";
    default:
      return "";
  }
}

export function formatBoardDisplayName(boardProfile, lang = "zh-CN") {
  if (!boardProfile) return "";
  if (lang === "en") {
    if (boardProfile.id === "rlcd42-mono") return "Waveshare ESP32-S3-RLCD-4.2 (Monochrome)";
    if (boardProfile.id === "rlcd42-tricolor") return "Waveshare ESP32-S3-Touch-RLCD-4.2C (Tri-color)";
  }
  return boardProfile.displayName;
}

export function formatConfirmAckText(binding, lang = "zh-CN") {
  if (lang === "en") {
    return `I have verified that the connected device is ${binding.boardName} (MAC ${binding.mac}) and matches the selected firmware.`;
  }
  return `我已核对实物为 ${binding.boardName}（MAC ${binding.mac}），且与所选固件一致。`;
}
