# BusTub Project 2：B+ 树索引

本分支用于第二次实验，基于已完成的 Project 1（`fb905e4`），继续使用其 Buffer Pool Manager。第一轮提交保留在 [main](https://github.com/milaqihe/bustub-initial/tree/main)。

## 本轮分工与开发分支

本轮分工已确认，编号对应第二次实验任务。组长为 **何佳绮（任务 5）**，公共页面与构建由任务 1 负责，组长统一审阅合并。

| 任务 | 负责人 / GitHub | 主要职责 | 开发分支 | 详细任务 |
| --- | --- | --- | --- | --- |
| 1 | 吴佳忆 / `wjy676` | 公共页、内部页、叶子页及公共集成 | `p2/01-pages` | [任务 1](docs/p2/tasks/01-pages.md) |
| 2 | 梁怡莲 / `yawyhdhdn` | 单点查询、插入、分裂与新根 | `p2/02-search-insert` | [任务 2](docs/p2/tasks/02-search-insert.md) |
| 3 | 肖子瑞 / `xxz00z` | 删除、借元素、合并与根收缩 | `p2/03-delete-web` | [任务 3](docs/p2/tasks/03-delete.md) |
| 4 | 吴雅卓 / `WUCROW2006` | 迭代器、独立测试与报告汇总 | `p2/04-iterator-quality` | [任务 4](docs/p2/tasks/04-iterator-quality.md) |
| 5 | 何佳绮 / `milaqihe` | 页面级并发控制与并发验证 | `p2/05-concurrency` | [任务 5](docs/p2/tasks/05-concurrency.md) |

**公共集成分支为 `project2`，五个任务的 PR 均以它为目标分支。** 每个任务分支已经包含本轮指南及负责人信息，按自己的任务页面开始即可。

- [任务总览、成员与开发顺序](docs/p2/README.md)
- [文件归属与接口交接](docs/p2/INTERFACES.md)
- [P2 构建、实际测试目标与打包](docs/p2/BUILD.md)
- [同步、推送和 PR 操作](docs/p2/GIT_WORKFLOW.md)
- [P2 报告与验收入口](reports/p2/README.md)

## 当前集成进度（2026-12-08）

共同开发分支为 `project2`。当前已合入：

| 成员 | 已交付内容 | 状态 |
| --- | --- | --- |
| 1 吴佳忆 | B+ 树页面原语 | #7 已合并，模块报告仍待补充 |
| 2 梁怡莲 | 查询、插入、多层分裂 | #9 已合并，集成时修复小缓冲池父指针问题 |
| 3 肖子瑞 | 删除、借元素、合并、根收缩 | #10 已合并，并完成并发集成与删除回归 |
| 4 吴雅卓 | 迭代器、扫描入口与边界测试 | #6 已审阅并合并 |
| 5 何佳绮 | 审阅集成；并发查询、插入、删除与扫描 | #8 已合并；#10 补齐并发删除、混合与扫描回归 |

**所有成员同步最新 project2；成员四可以开始完整独立验收并汇总报告与截图。**

```bash
# 在自己的任务分支保存或提交现有工作后执行
git fetch origin
git merge origin/project2
```

## 当前接口

- `GetValue` 为读锁点查；`Insert` 为页面级写锁 crabbing，重复键不会覆盖旧值。
- `FindLeafPage(key, leftmost)` / `FindLeafPageRead` 返回 **已 pin、已持读锁** 的叶子页；调用方先 RUnlatch，再 Unpin。
- `Remove` 已使用 DELETE context 自顶向下准备孩子，接入兄弟借位／合并、根收缩与回收；具体见[删除任务交接](docs/p2/tasks/03-delete.md)与[并发约定](docs/p2/contracts/05-concurrency.md)。
- 迭代器持有当前叶子的读锁与 pin；跨页 no-wait 冲突抛出 `ScanConflictException`，由扫描调用方明确重启。
- 并发分裂需要保留祖先与预分配页面，帧不足明确报错；资源回归验证已接受记录保持完整，未发布页面会回收。

## 验证与剩余工作

已执行 ASan / TSan 的页面锁、实际并发插入、点查、扫描及资源回归；课程原并发全部 5 项、独立并发 6 项、锁基础 12 项及新增删除集成 7 项分别重复 20 轮，每种 sanitizer 共 600 次。另有迭代器完整 10 项、普通插入 4 项、分裂布局与容量／顺序回归 3 项以及 P1 48 项回归。

PR #10 已补齐删除与并发集成：原删除 2 项、新增删除集成 7 项、原并发全部 5 项、完整迭代器 10 项通过；新删除集成与原并发各在本机 ASan/TSan 重复 20 轮。公共 CI 同步启用全部用例，Linux 结果见 [验收记录](reports/p2/acceptance.md)。成员四接下来完成独立完整验收、报告与截图汇总；成员一补充 `reports/p2/parts/01-pages.md`。

本轮最终完整验收后再创建 `project2 → main` 的提交 PR；`main` 当前继续保留第一轮 P1 最终版本。
