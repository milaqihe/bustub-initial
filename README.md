# BusTub Project 2：B+ 树索引

本分支用于第二次实验，基于已完成的 Project 1（`fb905e4`），继续使用其 Buffer Pool Manager。第一轮提交保留在 [main](https://github.com/milaqihe/bustub-initial/tree/main)。

## 本轮分工与开发分支

本轮分工已确认，编号对应第二次实验任务。组长为 **何佳绮（任务 5）**，公共页面与构建由任务 1 负责，组长统一审阅合并。

| 任务 | 负责人 / GitHub | 主要职责 | 开发分支 | 详细任务 |
| --- | --- | --- | --- | --- |
| 1 | 吴佳忆 / `wjy676` | 公共页、内部页、叶子页及公共集成 | `p2/01-pages` | [任务 1](docs/p2/tasks/01-pages.md) |
| 2 | 梁怡莲 / `yawyhdhdn` | 单点查询、插入、分裂与新根 | `p2/02-search-insert` | [任务 2](docs/p2/tasks/02-search-insert.md) |
| 3 | 肖子瑞 / `xxz00z` | 删除、借元素、合并与根收缩 | `p2/03-delete` | [任务 3](docs/p2/tasks/03-delete.md) |
| 4 | 吴雅卓 / `WUCROW2006` | 迭代器、独立测试与报告汇总 | `p2/04-iterator-quality` | [任务 4](docs/p2/tasks/04-iterator-quality.md) |
| 5 | 何佳绮 / `milaqihe` | 页面级并发控制与并发验证 | `p2/05-concurrency` | [任务 5](docs/p2/tasks/05-concurrency.md) |

**公共集成分支为 `project2`，五个任务的 PR 均以它为目标分支。** 每个任务分支已经包含本轮指南及负责人信息，按自己的任务页面开始即可。

- [任务总览、成员与开发顺序](docs/p2/README.md)
- [文件归属与接口交接](docs/p2/INTERFACES.md)
- [P2 构建、实际测试目标与打包](docs/p2/BUILD.md)
- [同步、推送和 PR 操作](docs/p2/GIT_WORKFLOW.md)
- [P2 报告与验收入口](reports/p2/README.md)

## 当前共同基线（2026-12-06）

`project2` 已集成页面模块 #7 与查询／插入／分裂模块 #9，并修复审计发现的小缓冲池父指针错误。成员三、四现在可以直接同步 `origin/project2`，继续删除和迭代器开发；不要等 #8，也不要复制其他分支的整份文件。

- **已可使用**：页面原语、唯一键点查、插入、叶子／内部页分裂、新根与 header 更新。
- **成员三**：实现 Remove、借元素、合并及根收缩，复用公共 FindLeafPage。
- **成员四**：实现 Begin/End 和 IndexIterator，复用叶链与公共 FindLeafPage。
- **成员五**：#8 是后续并发联调分支；当前 project2 为单线程基线，尚未完成并发插入／删除验收。

公共 project2 单线程基线的 `FindLeafPage(key, leftmost)` 返回已 pin、未加锁的叶子页；本 #8 并发分支已改为返回读锁＋pin，调用方先 RUnlatch 再 Unpin。两种阶段以各自分支的接口说明为准。

在自己的任务分支保存或提交现有工作后执行：

```bash
git fetch origin
git merge origin/project2
```

本轮基线验证覆盖 4 项插入、6 项页面、2 项分裂回归（含 3 页缓冲池和 90 组容量／顺序组合），以及 P1 48 项回归；删除、迭代器和完整并发验收由后续模块接入后执行。

课程教程将任务分为：Checkpoint 1 的页面类与单线程增删查，Checkpoint 2 的迭代器与并发索引。本组在此基础上拆成五个任务包，先完成单线程树，再集成迭代器和页面级 latch crabbing。

```bash
git clone https://github.com/milaqihe/bustub-initial.git
cd bustub-initial
git fetch origin
git switch --track origin/project2
```

已有克隆的同学不用重复 clone，阅读[推送指南](docs/p2/GIT_WORKFLOW.md)后切到自己认领的任务分支。P1 文档和已完成源码继续保留在仓库中，P2 的任务、报告和独立测试分别使用 `docs/p2/`、`reports/p2/`、`test/p2_quality/`。


## 2026-12-08 协作进度

| 成员 | 当前交付 | 接下来 |
| --- | --- | --- |
| 1 吴佳忆 | 页面模块 #7 已合入 | 配合页面接口及构建维护 |
| 2 梁怡莲 | 查询／插入／分裂 #9 已合入 | 配合后续联调与模块报告 |
| 3 肖子瑞 | 远端仍为初始分工提交，暂无实现 PR | 同步 project2，完成 Remove、借元素／合并、根收缩及测试 |
| 4 吴雅卓 | #6 已提交迭代器实现，已审阅合入 project2，并修复测试 header 初始化 | 继续独立验收、报告与截图汇总；删除后扫描待 3 号接入 |
| 5 何佳绮 | 审阅并集成 #6，#8 继续并发改造 | 并发查询、插入和扫描已在 #8 实现并通过重复测试；删除并发依赖 3 号 |

当前迭代器可运行的 9 项用例已通过；第 10 项 DeleteKeepsLeafChainIntact 仍保留原断言，待成员三 Remove 实现后纳入完整验收。公共 CI 明确列出本阶段执行范围，不将缺失的删除测试算为通过。
