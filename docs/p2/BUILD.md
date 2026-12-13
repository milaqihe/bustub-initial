# Project 2 构建与现场验收

最终成果见 main 的 [README](../../README.md)、[报告](../../reports/p2/report.md) 与[验收截图](../../reports/p2/acceptance.md)。从仓库根执行以下命令。

## 配置

团队 Linux CI：Ubuntu 22.04、Clang 14、CMake 3.31.10、C++17。安装 clang-14、clang-format-14、clang-tidy-14、python3-pip、zlib1g-dev，并使 CMake 3.31.10 在 PATH 中。

```bash
cmake -S . -B build/p2-asan -DCMAKE_BUILD_TYPE=Debug \
  -DBUSTUB_SANITIZER=address \
  -DCMAKE_C_COMPILER=clang-14 -DCMAKE_CXX_COMPILER=clang++-14 \
  -DCLANG_FORMAT_BIN=clang-format-14 -DCLANG_TIDY_BIN=clang-tidy-14
```

macOS 可省略后三行 Linux 工具参数，使用 AppleClang 与本机 clang-format。更换 compiler 或 sanitizer 时使用新目录。macOS ASan 不设置 detect_leaks；Linux CI 启用 leak 检查。

## 完整验收入口

```bash
cmake --build build/p2-asan --target check-p2 -j 4
cmake --build build/p2-asan --target check-p2-stress -j 4
cmake --build build/p2-asan --target check-p1 -j 4
cmake --build build/p2-asan --target check-p2-format
cmake --build build/p2-asan --target check-clang-tidy-p2
```

check-p2 覆盖 9 目标、55 用例：页面 6、插入 4、分裂 3、原删除 2、新删除集成 7、迭代器 10、锁 12、原并发 5、并发集成 6。课程删除原用例默认禁用，check-p2 已显式启用；单独执行时要带 `--gtest_also_run_disabled_tests`。

check-p2-stress 为 12+5+6+7 项各重复 20 轮，即 600 次；P1 回归 48 项。教程列举的 sequential_scale 独立目标在此框架不存在，规模用例 ScaleTestC1 已在插入目标内。

TSan 独立构建：

```bash
cmake -S . -B build/p2-tsan -DCMAKE_BUILD_TYPE=Debug -DBUSTUB_SANITIZER=thread
cmake --build build/p2-tsan --target check-p2 -j 4
TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 \
  cmake --build build/p2-tsan --target check-p2-stress -j 4
```

## 可视化与现场操作

```bash
cmake --build build/p2-asan --target demo-p2 -j 4
```

执行真实 C++ 树操作，核对集合、点查、扫描和 pin，输出 build/p2-asan/p2-demo.json。生成报告中的轨迹与图：

```bash
./build/p2-asan/bin/p2_demo reports/p2/assets/demo-trace.json
python3 scripts/p2_visualize.py
```

下载完整仓库后打开 reports/p2/index.html，可步进、拖动、播放 23 个实际结构状态。要现场自由插删，可运行课程原打印器：

```bash
cmake --build build/p2-asan --target b_plus_tree_printer -j 4
./build/p2-asan/bin/b_plus_tree_printer
# 输入 3 4 设置容量；i 40 插入，d 40 删除，p 打印，g tree.dot 导出，q 退出。
```

竞争基准单独运行：`cmake --build build/p2-asan --target check-p2-contention`。它使用 32 线程和约 1 GiB 内存磁盘，记录耗时；其结果不替代功能正确性验证。扩展 benchmark2 默认不执行。

## 课程源码包

```bash
cmake --build build/p2-asan --target submit-p2
unzip -l project2-submission.zip
```

CMake 原生 ZIP 包含 P2 原十文件、锁 context、Page/读写锁三个扩展头文件及 P1 六文件，共 19 个源码文件。报告、截图、构建脚本和可视化在完整 Git 仓库中；生成 ZIP 不提交 Git，最终 CI Artifact 可下载。

公开 CI 在 main / project2 推送及以两者为目标的 PR 执行，包含完整格式／tidy、P1 回归、ASan/TSan 与演示／包构建。命令分目标调用，兼容本机 Make 的并行 jobserver。
