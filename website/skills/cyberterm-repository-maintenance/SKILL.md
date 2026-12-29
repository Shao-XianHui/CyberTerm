---
name: cyberterm-repository-maintenance
description: 维护 CyberTerm 仓库文件治理、跨平台换行符与 vendor 二进制完整性、研究归档去重以及 .gitignore 隔离检查。
---

# CyberTerm 版本库维护技能（cyberterm-repository-maintenance）

## 1. 适用场景
- 里程碑收尾或提交 PR 前全面审查工作区文件；
- 排查跨平台（Windows/Linux）换行符引发的 `esptool-js` SHA-256 校验失败；
- 清理本地临时产物或按维护者批准清理 D 类冗余研究副本。

## 2. 前置条件
- 已阅读 [`website/docs/REPOSITORY-HYGIENE.md`](../../docs/REPOSITORY-HYGIENE.md) 与 [`website/docs/REPOSITORY-AUDIT.md`](../../docs/REPOSITORY-AUDIT.md)。

## 3. 工具和环境
- `git`、PowerShell 7、Node.js `>= 20.0.0`。

## 4. 标准操作流程
1. **检查工作区污染与 vendor 零改动**：
   ```powershell
   git status -sb
   git status -s -- website/vendor/
   git ls-files --eol -- website/vendor/esptool-js/
   ```
   确认 `website/vendor/esptool-js/{bundle.js,LICENSE}` 为 `i/lf w/lf attr/-text` 且无工作区差异。
2. **核验本地产物被严格忽略**：确认 `website/.local-prod/`、`website/research/node_modules/`、`.cyberterm/` 均未出现在 `git status` 中。
3. **四类文件逐项分类**：按 A（正式入库）/ B（研究归档）/ C（本地忽略）/ D（冗余待确认）更新 `REPOSITORY-AUDIT.md`。
4. **先提案后清理**：列出 D 类待删清单（含 SHA-256 去重证据），**取得维护者明确批准后再执行删除**。

## 5. 自动化测试命令
```bash
cd website
npm run test:static
npm run test
```

## 6. 安全边界
- **严禁**未经批准删除任何历史研究原始证据、`build/CyberTerm-V*.bin` 或 `TheHolyGrail/` 设备实拍照片；
- **严禁**未经授权执行 `git commit`、`git push`、`git merge` 或改写远端历史；
- **严禁**提交 `.pem` / `.key` / `.env` / SSH 凭据 / `node_modules/` / `website/.local-prod/`；
- **严禁**直接修改 `website/vendor/esptool-js/{bundle.js,LICENSE}` 内容。

## 7. 常见故障及恢复方法
- **Windows 下 vendor 文件显示 `w/crlf`**：确认根目录 `.gitattributes` 含 `/website/vendor/esptool-js/* binary`，然后移除本地缓存文件并 `git checkout -- website/vendor/esptool-js/bundle.js website/vendor/esptool-js/LICENSE`。
- **误将本地临时报告写入 `website/research/results/`**：核实默认 E2E 命令 `npm run test:e2e` 写入被忽略的 `website/.local-prod/reports/`，仅在传 `--archive-research` 时才写入归档目录。

## 8. 验收标准
- `git status -s -- website/vendor/` 为空；
- `cd website && npm run test:static` 全部通过；
- 无 C 类本地产物泄漏到暂存区或未跟踪列表。

## 9. 相关知识文档链接
- [版本库治理规范](../../docs/REPOSITORY-HYGIENE.md)
- [逐文件审查报告](../../docs/REPOSITORY-AUDIT.md)
- [质量门禁规范](../../docs/QUALITY-GATES.md)
