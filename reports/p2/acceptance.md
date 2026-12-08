# P2 验收计划与执行记录

状态：2026-12-08 组长集成回归已执行，记录见下方；成员四的独立完整验收、最终报告和截图汇总待完成。PR #10 删除实现与并发集成已合入，相关测试已启用。历史计划中的“未执行”在本轮阶段表中按实际结果更新。

## 被测版本与环境

- 被测提交、分支、执行日期、执行人：待执行后填写。
- 系统、架构、编译器、CMake、构建类型、Sanitizer：待执行后填写。
- 完整配置、构建和运行命令：待执行后填写。
- 线程数、操作次数、容量、随机种子和超时：按实际负载填写。

## 计划覆盖

| 项目 | 对应负责人 | 当前结果 |
| --- | --- | --- |
| 页面初始化、size、容量和页内原语 | 1 | 页面 6 项通过；本人模块报告仍待补充 |
| 空树、查询、重复插入、连续分裂、根更新 | 2 | 插入 4 项、分裂与容量／顺序回归 3 项通过 |
| 正常删除、借元素、合并、根收缩 | 3 | 原删除 2 项、新增删除集成 7 项通过 |
| Begin/End、指定起点、空树与跨页扫描 | 4 | 完整 10 项通过，包含删除后叶链扫描 |
| 并发插入与叶链协作 | 5，4 独立验证 | 课程并发插入 2 项、独立并发／资源 6 项、锁基础 12 项；ASan/TSan 各 20 轮通过 |
| 并发删除、混合、contention | 5，4 独立验证 | 原并发全部 5 项 ASan/TSan 各 20 轮通过；contention 基准完成 |
| ASan、TSan 与重复 | 5 集成回归，4 独立汇总 | 课程并发 5、独立并发 6、锁基础 12、删除集成 7 项各 20 轮，共 600 次／种；保留死锁检查 |
| P1 回归、格式、tidy、提交包 | 1 / 组长 | P1 48 项及本轮格式通过；最终全量 tidy 与 19 文件提交包待最终验收 |

## 2026-12-08 阶段回归证据（何佳绮）

并发源代码被测提交 b4838e4；此后集成提交只统一文档与 CI 入口。Linux Clang 14 的实际结果：

- [并发查询／插入／扫描 ASan 与 TSan](https://github.com/milaqihe/bustub-initial/actions/runs/47972141623)：两项均通过，执行课程并发插入、独立实际并发与资源、锁基础各 20 轮，另执行迭代器 9 项；ASan 追加 P1 回归。
- [插入／页面／分裂／迭代器基础回归](https://github.com/milaqihe/bustub-initial/actions/runs/47972141695)：通过。
- 本机 Debug ASan／TSan 结果、参数与资源模型见 [成员五说明](parts/05-concurrency.md)。

以上为 #8 阶段的历史证据。#10 已启用完整删除与扫描，见下方本轮记录。成员四继续补独立验收、最终提交版本、截图与汇总。

本仓库的删除用例默认带 DISABLED_，验收命令要包含 `--gtest_also_run_disabled_tests`，记录实际执行数量。

## 单次实际记录

```text
日期与执行者：
被测提交和工作区修改：
目标、用例与完整命令：
环境与 Sanitizer：
参数、线程数、容量、种子、操作次数、超时：
预期与独立判断依据：
实际结果、数量、耗时及错误摘要：
缺陷、修复 PR 和回归结果：
截图位置：
```

## 缺陷与复测

实际发现问题后记录最小复现并交对应负责人；修复合并后运行相同回归。最终结论对应最终 project2 版本，不使用旧版本结果代替。

## 2026-12-08 删除集成回归（何佳绮，PR #10）

本机 macOS arm64、AppleClang 21、CMake 3.31、Debug，分别使用 address 与 thread sanitizer。实际目标及结果：原删除（显式启用 DISABLED_）2/2、完整迭代器 10/10；原并发 5 项与新增删除集成 7 项各在 ASan/TSan 重复 20 轮。ASan 追加锁基础 12 项、并发插入集成 6 项和 P1 48 项，均通过。contention 原计时基准运行完成，不用它代替正确性核对。

新测试 `b_plus_tree_delete_integration_test` 覆盖多种小容量／删除顺序、多层最小占用边界、删空重插、随机 set 对照、并发删插、重复删除和删除期间扫描。检查独立剩余集合、父指针、统一叶深、分隔范围、叶链、header 唯一记录和 pin 释放。Linux Clang 14 CI 保留完整死锁检测：[基础回归](https://github.com/milaqihe/bustub-initial/actions/runs/48008339075)、[ASan/TSan 完整重复回归](https://github.com/milaqihe/bustub-initial/actions/runs/48008339082)。

```bash
cmake --build build/p2-asan --target b_plus_tree_delete_test b_plus_tree_delete_integration_test b_plus_tree_concurrent_test p2_quality_iterator_test -j 4
./build/p2-asan/test/b_plus_tree_delete_test --gtest_also_run_disabled_tests
./build/p2-asan/test/b_plus_tree_delete_integration_test --gtest_repeat=20 --gtest_break_on_failure
./build/p2-asan/test/b_plus_tree_concurrent_test --gtest_repeat=20 --gtest_break_on_failure
./build/p2-asan/test/p2_quality_iterator_test
# thread sanitizer 使用独立构建目录，运行相同目标。
```


最终被测源提交：`4e6d856`（PR #10）。上述 Linux Clang 14 基础回归及完整 ASan/TSan 工作流均已通过：每种 sanitizer 的原并发 5 项、独立并发 6 项、锁基础 12 项和删除集成 7 项各重复 20 轮，共 600 次；另有页面、完整迭代器、原删除及 ASan P1 回归。合并提交仅同步团队状态和验收链接，不再改动被测源码。
