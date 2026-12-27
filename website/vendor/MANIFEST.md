# Third-Party Runtime Dependency Manifest (`website/vendor/`)

本网站坚持 **Minimal Dependencies** 原则，运行时不从任何 CDN、GitHub Raw 或外部域名加载脚本、字体或样式。唯一运行时第三方依赖为经评审的必要例外：**`esptool-js`**，且仅在用户主动操作烧录区时按需动态加载（页面初始阅读不加载）。

## 固定依赖清单

| 项目 | 值 |
|---|---|
| 包名与版本 | `esptool-js@0.8.0` |
| 上游仓库 | `https://github.com/espressif/esptool-js` |
| 上游发布包 | `https://registry.npmjs.org/esptool-js/-/esptool-js-0.8.0.tgz` |
| Tarball Integrity (npm) | `sha512-y6hEAzwBgL4rdIoo1/SNQ08t9PrgjsziDkiPLZyKUK9cJHs6PUct8VHupNBt+mAaRk7DE49C7lyNORS91od4aQ==` |
| Tarball SHA-256 | `ee96f3a35bd8ac47e10cd8789c4060174c191620caa79a59694ffb456fa3c762` |
| 许可证 | Apache-2.0（完整原文见 `website/vendor/esptool-js/LICENSE`） |
| 打包内含传递依赖 | `pako` (`^2.1.0`, MIT)、`atob-lite` (`^2.0.0`, Apache-2.0 / MIT)、`esp-flasher-stub` (`^1.5.0`, Apache-2.0 / GPLv2-with-exception stub binary) |

## 本地部署文件与校验值

| 本地路径 | 字节数 | SHA-256 |
|---|---:|---|
| `website/vendor/esptool-js/bundle.js` | `337,121` | `63ad69922748e250fda9b1949609a96179c5bf6ede150988cfd5e6c3230bb852` |
| `website/vendor/esptool-js/LICENSE` | `11,365` | `1c25f29242785d63e9adb0be7fdc137551dfbbc0756b622fcd26d9cd7de3a4f3` |

## 可复现核验方法

```powershell
# 从官方 npm 仓库拉取同版本包并逐字节比对 SHA-256
npm pack esptool-js@0.8.0
tar -xf esptool-js-0.8.0.tgz package/bundle.js package/LICENSE
Get-FileHash -Algorithm SHA256 esptool-js-0.8.0.tgz, package/bundle.js, package/LICENSE
```

> 说明：`bundle.js` 为 `esptool-js@0.8.0` 官方发布包内直接提供的独立浏览器 ESM 产物，不依赖运行时 Node.js、npm 或外部 CDN。
