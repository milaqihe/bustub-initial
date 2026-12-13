# Project 2 最终成果入口

最终版本统一在仓库 `main`。本轮两个 Checkpoint 均已实现，运行结果见以下材料。

| 材料 | 内容 |
| --- | --- |
| [完整实验报告](report.md) | 页面、插删、迭代器、并发、真实树图、测试与分工 |
| [交互式成果页](index.html) | 下载仓库后用浏览器打开；23 步实际树状态可逐步播放 |
| [验收记录与截图](acceptance.md) | 环境、命令、数量、Clang 14、ASan/TSan 和 CI |
| [页面说明](parts/01-pages.md) | 吴佳忆 · 页内原语与不变量 |
| [查询与插入](parts/02-search-insert.md) | 梁怡莲 · 单点查询、分裂与新根 |
| [删除与再平衡](parts/03-delete.md) | 肖子瑞 · 借位、合并与根收缩 |
| [迭代器与独立质量](parts/04-iterator-quality.md) | 吴雅卓 · 范围扫描、边界测试、原始截图 |
| [并发与集成](parts/05-concurrency.md) | 何佳绮 · 页面锁、资源、审阅和最终交付 |

`assets/` 保存实际终端截图、真实树状态 `demo-trace.json` 和由它生成的 SVG 图。`scripts/p2_visualize.py` 可重新生成图与 HTML，原始构建日志留在构建目录；公开可复现日志由 GitHub Actions 保存。
