# BusTub Project 2 · B+ 树索引

本实验在第一轮 Buffer Pool Manager 的基础上实现 B+ 树索引，支持单点查询、插入、删除、有序扫描和页面级并发，完成两个 Checkpoint 的任务。

[实验报告](reports/p2/report.md) · [测试结果与截图](reports/p2/acceptance.md) · [B+ 树可视化](reports/p2/visualization.md) · [运行与复现](docs/p2/BUILD.md)

[![P2 基础与静态检查](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-baseline.yml/badge.svg?branch=main)](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-baseline.yml)
[![P2 ASan / TSan 并发检查](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-concurrency.yml/badge.svg?branch=main)](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-concurrency.yml)

## 实验成果一览

| 项目 | 结果 | 查看详情 |
| --- | --- | --- |
| 功能与资源管理 | 55 项用例通过，覆盖页面、插删、扫描和并发 | [功能测试](reports/p2/acceptance.md#1-功能与资源55-个不同-p2-用例) |
| 并发与内存检查 | ASan、TSan 分别通过 600 次重复检查 | [并发测试](reports/p2/acceptance.md#2-并发重复asan--tsan-分开运行) |
| 第一轮功能回归 | P1 的 48 项用例通过 | [回归结果](reports/p2/acceptance.md#4-p1-回归与四号独立截图) |
| 结构可视化 | 23 步运行状态，展示分裂、合并、根收缩与重插 | [查看树的变化](reports/p2/visualization.md) |
| 构建与提交 | 格式、静态检查通过，可生成课程源码包 | [构建说明](docs/p2/BUILD.md) |

<details>
<summary>查看系统结构</summary>

![系统架构](reports/p2/assets/architecture.svg)

</details>

## B+ 树的结构变化

下图取自本项目的运行结果。叶子页容量设为 3、内部页容量设为 4，便于观察少量插入和删除如何改变树的结构。

![实际多层分裂结果](reports/p2/assets/tree-full.svg)

![删除后的根收缩](reports/p2/assets/tree-root-shrink.svg)

[首次分裂](reports/p2/assets/tree-first-split.svg) · [删除与合并](reports/p2/assets/tree-merge.svg) · [单叶根](reports/p2/assets/tree-single-root.svg) · [删空](reports/p2/assets/tree-empty.svg) · [重新插入](reports/p2/assets/tree-reinsert.svg)

## 实验材料

| 材料 | 内容 |
| --- | --- |
| [实验报告](reports/p2/report.md) | 核心设计、实现过程、实验结果与成员分工 |
| [测试结果与截图](reports/p2/acceptance.md) | 功能测试、并发测试及运行记录 |
| [B+ 树可视化](reports/p2/visualization.md) | 插入、分裂、合并与根收缩的逐步展示 |
| [运行与复现](docs/p2/BUILD.md) | 环境配置、编译步骤和测试命令 |

## 运行与复现

建议环境：Ubuntu 22.04、Clang 14、CMake 3.31.10；也支持 macOS AppleClang。配置 ASan 构建后运行：

```bash
cmake -S . -B build/p2-asan -DCMAKE_BUILD_TYPE=Debug -DBUSTUB_SANITIZER=address
cmake --build build/p2-asan --target check-p2 -j 4
cmake --build build/p2-asan --target check-p1 -j 4
cmake --build build/p2-asan --target check-p2-stress -j 4
cmake --build build/p2-asan --target demo-p2 -j 4
cmake --build build/p2-asan --target submit-p2
```

`check-p2` 显式启用课程原有的两个禁用删除用例；`demo-p2` 生成 `build/p2-asan/p2-demo.json`；`submit-p2` 在仓库根生成 `project2-submission.zip`。TSan 使用另一目录并设置 `-DBUSTUB_SANITIZER=thread`。完整命令见[构建指南](docs/p2/BUILD.md)。

## 运行截图

![P2 完整功能验收](reports/p2/assets/02-p2-functional.png)

[迭代器 10 项](reports/p2/assets/01-build-test.png) · [ASan 600 次](reports/p2/assets/03-asan-stress.png) · [TSan 600 次](reports/p2/assets/04-tsan-stress.png) · [P1 48 项](reports/p2/assets/05-p1-regression.png) · [竞争基准与演示](reports/p2/assets/06-contention-demo.png)

各项测试的运行环境、命令和结果见[测试记录](reports/p2/acceptance.md)。

## 成员分工

| 成员 | 负责内容 | 主要提交 | 模块说明 |
| --- | --- | --- | --- |
| 1 · 吴佳忆 / `wjy676` | 公共页、内部页、叶子页与页内原语 | [#7](https://github.com/milaqihe/bustub-initial/pull/7) | [页面](reports/p2/parts/01-pages.md) |
| 2 · 梁怡莲 / `yawyhdhdn` | 单点查询、插入、多层分裂与新根 | [#9](https://github.com/milaqihe/bustub-initial/pull/9) | [查询与插入](reports/p2/parts/02-search-insert.md) |
| 3 · 肖子瑞 / `xxz00z` | 删除、兄弟借位、合并与根收缩 | [#10](https://github.com/milaqihe/bustub-initial/pull/10) | [删除](reports/p2/parts/03-delete.md) |
| 4 · 吴雅卓 / `WUCROW2006` | 迭代器、独立边界测试、验收记录与截图 | [#6](https://github.com/milaqihe/bustub-initial/pull/6) / [#11](https://github.com/milaqihe/bustub-initial/pull/11) | [迭代器与质量](reports/p2/parts/04-iterator-quality.md) |
| 5 · 何佳绮 / `milaqihe`（组长） | 页面级并发、审阅集成、完整回归与最终可视化交付 | [#8](https://github.com/milaqihe/bustub-initial/pull/8) / 最终集成 | [并发与集成](reports/p2/parts/05-concurrency.md) |

第一轮实验的报告和运行截图保留在 [Project 1](reports/p1/README.md)。
