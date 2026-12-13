# Project 2 最终验收记录

执行日期：**2026-12-13**。组长何佳绮完成全组最终集成、补测、报告与截图整理；吴雅卓的独立 WSL 迭代器验收见 PR #11。最终提交入口为仓库 `main`，完整报告见 [report.md](report.md)。

## 版本、环境与证据

| 记录 | 实际版本 / 环境 | 范围 |
| --- | --- | --- |
| 吴雅卓独立验收 | `f7ca6fd`，WSL Ubuntu 22.04，Clang 14，CMake 3.31，Debug | 10 项迭代器；12-09 记录 42 ms，12-11 原截图另一轮 37 ms |
| 本机完整功能 | `6710521`，macOS 26.4 arm64，AppleClang 21.0.0，CMake 3.31.10，Debug ASan | P2 55 项、P1 48 项、格式、重新构建演示和提交包 |
| 本机重复并发 | `71e21b1`，同一 Mac，独立 address / thread 构建目录 | ASan 600 次、TSan 600 次；其后 `6710521` 仅修正私有变量命名与页号表达 |
| Linux 源码完整回归 | `6710521`，Ubuntu 22.04，Clang 14，CMake 3.31.10，Debug | 基础与完整功能、ASan/TSan 重复、Clang 格式、完整 P2 clang-tidy、P1、演示与源码包 |

**最终 Linux 实际通过记录：**

- [基础、统一验收、Clang 14 格式／tidy、演示与提交包](https://github.com/milaqihe/bustub-initial/actions/runs/49077116760)。
- [ASan 与 TSan 完整并发／删除重复回归](https://github.com/milaqihe/bustub-initial/actions/runs/49077156334)。
- [P1 专项 CI](https://github.com/milaqihe/bustub-initial/actions/runs/49077156347)。

最终报告、图像与演示页在上述被测源码之上整理；合并后的 `main` 继续触发相同公开 CI。工作流运行页面可下载源码包和演示数据，仓库始终保留报告及图片。

## 1. 功能与资源：55 个不同 P2 用例

| 目标 | 数量 | 实际结果 |
| --- | ---: | --- |
| b_plus_tree_page_test | 6 | 通过 |
| b_plus_tree_insert_test | 4 | 通过 |
| b_plus_tree_split_regression_test | 3 | 通过 |
| b_plus_tree_delete_test（显式启用禁用项） | 2 | 通过 |
| b_plus_tree_delete_integration_test | 7 | 通过 |
| p2_quality_iterator_test | 10 | 通过 |
| b_plus_tree_latch_test | 12 | 通过 |
| b_plus_tree_concurrent_test | 5 | 通过 |
| b_plus_tree_concurrent_integration_test | 6 | 通过 |
| **总计** | **55** | **全部通过** |

独立结构断言覆盖父指针、分隔键路由范围、页面容量、叶深一致、叶链顺序、根号与 Header 唯一记录、pin 释放。随机混合结果与 std::set 对照，点查核对 RID；没有用实现内部返回值代替独立预期。

![P2 最终功能验收](assets/02-p2-functional.png)

## 2. 并发重复：ASan / TSan 分开运行

| 目标 | 每轮用例 | 轮数 | 每种 sanitizer 的执行次数 |
| --- | ---: | ---: | ---: |
| b_plus_tree_latch_test | 12 | 20 | 240 |
| b_plus_tree_concurrent_test | 5 | 20 | 100 |
| b_plus_tree_concurrent_integration_test | 6 | 20 | 120 |
| b_plus_tree_delete_integration_test | 7 | 20 | 140 |
| **合计** | **30** | **各 20** | **600** |

ASan 与 TSan 分别 600 次通过。Linux ASan 使用 `detect_leaks=1:halt_on_error=1`；TSan 使用 `halt_on_error=1:second_deadlock_stack=1`，保留死锁检查，无 suppression。macOS 的 ASan 不设置不支持的 detect_leaks。

并发场景包括不同线程插入／点查、同键竞争、叶子分裂时扫描、并发删插、重复删除与删除期间扫描。每线程独立 Transaction。扫描冲突明确重启，最终结果核对有序、无重复与稳定键完整；扫描不提供事务快照。

![ASan 600 次](assets/03-asan-stress.png)
![TSan 600 次](assets/04-tsan-stress.png)

## 3. 边界与压力参数

| 场景 | 参数 |
| --- | --- |
| 分裂容量／顺序矩阵 | 测试源码中的 90 组组合，检查父指针、容量、叶链与根 |
| 删除容量矩阵 | (2,3)、(3,3)、(3,4)、(4,3)、(4,4)、(5,5)，每组 4 种删除顺序，32 键；shuffle 种子 71 / 23 |
| 内部最小容量 | internal=2，leaf=2/3，12 键删除边界 |
| 随机混合 | 固定种子、1000 次操作，与独立 set 持续对照 |
| 并发删插与点查 | 预置 1..600；3 个删除线程、2 个插入线程和 1 个稳定键读取线程 |
| 并发重复删除 | 4 线程重复删除 1..300，保留集独立核对 |
| 竞争计时 | 原 benchmark，32 线程，4 次交替有外部互斥／原生并发；约 1 GiB 内存磁盘，单独运行 |
| 超时 | CI job 20 分钟，CTest 单项 120 秒；重复目标遇断言失败立即停止 |

本次 Mac 竞争基准完成，具体 Normal/Serialized 毫秒和 Ratio 保留在原始截图中。该基准用于展示竞争负载运行，不把单次比值作为性能优势。默认禁用的 benchmark2 为扩展计时项，未列入 55 项功能用例。

![竞争基准及演示](assets/06-contention-demo.png)

## 4. P1 回归与四号独立截图

P1 原测试与独立质量／集成回归 **48/48** 通过，覆盖 Hash、LRU-K、BufferPoolManager、脏页写回、替换、pin、并发和资源。四号提供的原始迭代器截图显示完整 **10/10**。

![P1 48 项](assets/05-p1-regression.png)
![吴雅卓原始 WSL 截图](assets/01-build-test.png)

## 5. 构建、格式、静态检查与源码包

Clang 14 Linux 最终 CI 的 `check-p2-format`、`check-clang-tidy-p2` 均通过，后者使用仓库原 clang-tidy 配置与 warnings-as-errors，未为本轮关闭检查。`submit-p2` 生成 **19 个源码文件**的课程包：P2 原十文件、锁 context、Page/读写锁扩展三个头文件及 P1 六文件。

CMake 原生 ZIP 生成可跨平台使用。生成包不放入 Git 版本历史；老师可从 CI Artifact 下载，或克隆仓库后执行 `submit-p2`。

![Linux 最终静态检查和提交包](assets/07-linux-ci.png)

## 6. 可复现命令

Linux 推荐依赖为 clang-14、clang-format-14、clang-tidy-14、CMake 3.31.10 和 zlib 开发包。在仓库根执行，每个目标单独调用以兼容本机 Make 工具链：

```bash
cmake -S . -B build/p2-asan -DCMAKE_BUILD_TYPE=Debug \
  -DBUSTUB_SANITIZER=address \
  -DCMAKE_C_COMPILER=clang-14 -DCMAKE_CXX_COMPILER=clang++-14 \
  -DCLANG_FORMAT_BIN=clang-format-14 -DCLANG_TIDY_BIN=clang-tidy-14
cmake --build build/p2-asan --target check-p2 -j 4
cmake --build build/p2-asan --target check-p2-stress -j 4
cmake --build build/p2-asan --target check-p1 -j 4
cmake --build build/p2-asan --target check-p2-format
cmake --build build/p2-asan --target check-clang-tidy-p2
cmake --build build/p2-asan --target demo-p2 -j 4
cmake --build build/p2-asan --target submit-p2

cmake -S . -B build/p2-tsan -DCMAKE_BUILD_TYPE=Debug \
  -DBUSTUB_SANITIZER=thread \
  -DCMAKE_C_COMPILER=clang-14 -DCMAKE_CXX_COMPILER=clang++-14
cmake --build build/p2-tsan --target check-p2 -j 4
TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 \
  cmake --build build/p2-tsan --target check-p2-stress -j 4
```

macOS 省略 Linux 编译器路径，使用 AppleClang；ASan 与 TSan 始终使用不同目录。单独原删除目标带 `--gtest_also_run_disabled_tests`；统一 check-p2 已显式启用。

## 7. 真实树图与演示数据

`p2_demo` 在真实 B+ 树上执行 23 步，逐步记录页号、父号、分隔键、孩子引用、next、树高、全扫描、Begin(35)、GetValue(30) 与剩余 pin；扫描和点查由 std::set 独立判断。演示容量为 leaf=3、internal=4、buffer=64。

```bash
cmake --build build/p2-asan --target p2_demo -j 4
./build/p2-asan/bin/p2_demo reports/p2/assets/demo-trace.json
python3 scripts/p2_visualize.py
```

结果是 [原始 JSON](assets/demo-trace.json)、7 张结构 SVG、一张架构图和 [交互 HTML](index.html)。后者下载仓库后打开即可，支持步进、拖动、播放与原始 JSON 查看；它播放实际导出的运行轨迹。

## 8. 截图来源

| 文件 | 来源 |
| --- | --- |
| 01-build-test.png | 吴雅卓 WSL 原始构建与 10 项测试截图，PR #11 |
| 02-p2-functional.png | Mac 真实终端；6710521 的 55 项功能测试摘要 |
| 03-asan-stress.png | Mac 真实终端；71e21b1 的 ASan 600 次日志统计 |
| 04-tsan-stress.png | Mac 真实终端；71e21b1 的 TSan 600 次日志统计 |
| 05-p1-regression.png | Mac 真实终端；71e21b1 的 48 项 CTest 回归 |
| 06-contention-demo.png | Mac 真实终端；71e21b1 的原竞争计时与 C++ 演示输出 |
| 07-linux-ci.png | GitHub CLI 实时查询最终 Clang 14 CI 的步骤结果 |

组长截图中的紧凑视图由 `scripts/p2_results.py` 读取实际日志提取，不是伪造 GTest 输出。原始本机日志在 build/final-delivery；公开日志从上述 CI 直接查看，命令与目标均已提交，可在老师的环境重跑。


## 最终交付分支复验

最终交付分支提交 **`0cb6e65`** 已将全部报告、7 张截图、23 步轨迹与演示脚本纳入。它保留 `6710521` 的核心索引实现，并在演示中额外核对重复键拒绝后原 RID 不变。

- [最终基础验收、完整 clang-tidy、包与报告 Artifact](https://github.com/milaqihe/bustub-initial/actions/runs/49077782350)：通过。
- [最终 ASan / TSan 并发与删除重复检查](https://github.com/milaqihe/bustub-initial/actions/runs/49077779360)：两项通过。
- [最终 P1 专项回归](https://github.com/milaqihe/bustub-initial/actions/runs/49077782339)：通过。

main 的合并提交只在上述交付上追加本段验证链接，生产源码、测试和演示数据保持该被测版本。老师直接访问仓库 main，即可查看最终报告、截图、源码与复现入口。
