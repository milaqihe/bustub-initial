# BusTub Project 2 · B+ 树索引

![系统架构](reports/p2/assets/architecture.svg)

**本仓库 `main` 为第二次实验最终验收入口。** 在第一轮 Buffer Pool Manager 上，已完成 B+ 树页面、单点查询、插入与多层分裂、删除与再平衡、有序范围扫描、页面级并发控制。第一轮报告保留在 [Project 1](reports/p1/README.md)。

[![P2 基础与静态检查](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-baseline.yml/badge.svg?branch=main)](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-baseline.yml)
[![P2 ASan / TSan 并发检查](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-concurrency.yml/badge.svg?branch=main)](https://github.com/milaqihe/bustub-initial/actions/workflows/p2-concurrency.yml)

| 老师可以从这里开始 | 内容 |
| --- | --- |
| **[完整实验报告](reports/p2/report.md)** | 设计、真实树图、实现要点、测试、问题修复与五人分工 |
| **[验收记录与全部截图](reports/p2/acceptance.md)** | 实际命令、环境、用例数量、ASan / TSan、Clang 14 检查及 CI 链接 |
| **[交互可视化 HTML](reports/p2/index.html)** | 下载仓库后打开：23 步真实树状态，可前后切换、拖动与播放 |
| [构建与现场演示](docs/p2/BUILD.md) | 配置、统一验收、交互打印器、演示数据和提交包 |

## 已交付的成果

| 验证层次 | 实际结果 | 如何复现 |
| --- | ---: | --- |
| P2 功能、结构与资源 | **55 项通过 / 9 个目标** | `check-p2` |
| ASan 重复并发与删除 | **600 次通过** | address 构建中 `check-p2-stress` |
| TSan 重复并发与删除 | **600 次通过** | thread 构建中 `check-p2-stress` |
| P1 继承回归 | **48 项通过** | `check-p1` |
| 真实结构演示 | **23 步，逐步与独立集合核对** | `demo-p2` |
| 代码与交付 | Clang 14 格式、完整 P2 clang-tidy、19 文件源码包 | CI / `check-p2-format` / `submit-p2` |

55 是不同 P2 用例的数量；600 是每种 sanitizer 中四组测试各重复 20 轮的执行次数，两个口径分别记录。并发扫描采用明确的冲突重试语义，详见报告与接口说明。

## 真实 B+ 树：插入、合并、根收缩

下面的页面号、分隔键和叶子链来自本仓库 C++ 演示程序，而非手绘的假想结构。叶子页容量 3、内部页容量 4，使少量操作即可看见多层变化。

![实际多层分裂结果](reports/p2/assets/tree-full.svg)

![删除后的根收缩](reports/p2/assets/tree-root-shrink.svg)

[首次分裂](reports/p2/assets/tree-first-split.svg) · [删除与合并](reports/p2/assets/tree-merge.svg) · [单叶根](reports/p2/assets/tree-single-root.svg) · [删空](reports/p2/assets/tree-empty.svg) · [重新插入](reports/p2/assets/tree-reinsert.svg)

## 一条命令做完整功能验收

建议环境：Ubuntu 22.04、Clang 14、CMake 3.31.10；也支持 macOS AppleClang。配置地址检查后运行：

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

截图为真实终端截屏；组长的汇总视图从实际 GTest / CTest 日志提取数量，版本与统计口径见验收记录。

## 五人分工与提交记录

| 成员 | 负责内容 | 主要提交 | 模块说明 |
| --- | --- | --- | --- |
| 1 · 吴佳忆 / `wjy676` | 公共页、内部页、叶子页与页内原语 | [#7](https://github.com/milaqihe/bustub-initial/pull/7) | [页面](reports/p2/parts/01-pages.md) |
| 2 · 梁怡莲 / `yawyhdhdn` | 单点查询、插入、多层分裂与新根 | [#9](https://github.com/milaqihe/bustub-initial/pull/9) | [查询与插入](reports/p2/parts/02-search-insert.md) |
| 3 · 肖子瑞 / `xxz00z` | 删除、兄弟借位、合并与根收缩 | [#10](https://github.com/milaqihe/bustub-initial/pull/10) | [删除](reports/p2/parts/03-delete.md) |
| 4 · 吴雅卓 / `WUCROW2006` | 迭代器、独立边界测试、验收记录与截图 | [#6](https://github.com/milaqihe/bustub-initial/pull/6) / [#11](https://github.com/milaqihe/bustub-initial/pull/11) | [迭代器与质量](reports/p2/parts/04-iterator-quality.md) |
| 5 · 何佳绮 / `milaqihe`（组长） | 页面级并发、审阅集成、完整回归与最终可视化交付 | [#8](https://github.com/milaqihe/bustub-initial/pull/8) / 最终集成 | [并发与集成](reports/p2/parts/05-concurrency.md) |

共同开发分支为 `project2`，最终成果统一进入 `main`。保留各成员原始提交；组长的修复、测试与报告整理单独记录。
