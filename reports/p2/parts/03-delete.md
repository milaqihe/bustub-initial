# 任务 3：删除与再平衡

- 姓名 / GitHub：肖子瑞 / `xxz00z`。
- 开发分支：`p2/03-delete-web`（实际提交 PR 的分支）。
- 对应 PR：[PR #10](https://github.com/milaqihe/bustub-initial/pull/10)；初始提交 `93cc850`，随后由组长完成并发集成。

## 成员三提交的初始设计（历史记录）

主要实现位于 `src/storage/index/b_plus_tree.cpp` 的 `BPlusTree::Remove`，不改变 `b_plus_tree.h` 的公开接口。删除过程按以下顺序执行：

1. 通过 `FindLeafPage` 定位目标叶子；空树、键不存在时直接返回。
2. 删除叶子记录，比较删除前后的最小键；若最小键改变，沿父指针向上找到第一个非最左孩子并更新对应分隔键。
3. 叶子下溢时优先向左兄弟借，再尝试向右兄弟借；借位后更新父分隔键。当前叶子是父节点第一个孩子时，还要把新的子树最小键继续向祖先传播。
4. 无法借位时合并叶子：优先并入左兄弟，否则把右兄弟并入当前叶子。页面原语负责接续 `next_page_id`，父节点删除被合并页对应的孩子目录项，之后回收废页。
5. 从父内部页开始向上处理下溢。内部页借位时把祖先分隔键下推到接收页，并更新上移/下移孩子的 `parent_page_id`；合并时把父分隔键作为中间键并入内部页，再移除父目录项。
6. 根内部页只有一个孩子时收缩树高；若新根仍是只有一个孩子的内部页，继续收缩。根变空时将 `root_page_id_` 设为 `INVALID_PAGE_ID` 并回收页面。
7. 根页变化通过 `UpdateRootPageId` 同步到 Header Page。空树重新插入时，若索引记录已经存在则更新记录，而不是再次插入重复名称。

页面操作期间遵守 pin/unpin 顺序；需要修复孩子父页编号时，在释放当前节点页面后再通过 `SetChildParent` 获取孩子页，避免小缓冲池中因同时 pin 太多页面而失败。并发 latch 与事务删除页集合仍由 5 号后续接入，本实现是单线程删除基线。

## 具体示例与图

`DeleteRebalanceSmallPages` 使用叶子页/内部页容量 `3/3`，插入键 `1..20`，先删除所有偶数，再删除剩余奇数。该序列覆盖叶子借位、叶子合并、内部页向上再平衡、根收缩和最终空树。

`DeleteRebalanceVariousOrders` 使用容量组合 `(3,3)`、`(3,4)`、`(4,3)`、`(4,4)`、`(5,5)`，每组分别采用升序、降序、固定种子随机和两端交替删除；插入顺序也包含有序和固定种子随机两类。每删除一个键，就重新查询全部 48 个键，检查剩余键仍可查、已删除键不可查。

`DeleteRebalanceSmallBufferPool` 使用 4 个 buffer frame 和 `3/3` 页面容量，插入 32 个键后从两端交替删除，检查小缓冲池下页面获取、释放和最终空树。

## 成员三提交时自述的测试结果（历史记录）

以下为成员三的原始自述。PR 最初只上传了树头文件、实现文件和本报告，未包含其所述的三个新增测试和 `run_member3_tests.sh`；当前仓库实际验证结果以下方集成记录为准。

测试环境：Linux 容器，CMake 3.31.6，Clang 17.0.0，C++17，AddressSanitizer。项目推荐 Clang 14；本轮使用 Clang 17 完成构建，CMake 给出版本建议警告但没有编译错误。

配置命令：

```bash
cmake -S . -B build/p2-agent-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DBUSTUB_SANITIZER=address \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
```

构建及运行删除测试：

```bash
cmake --build build/p2-agent-asan --target b_plus_tree_delete_test -j 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
  ./build/p2-agent-asan/test/b_plus_tree_delete_test --gtest_also_run_disabled_tests
```

删除测试结果：**5/5 通过**，其中显式启用了原有的 `DISABLED_DeleteTest1`、`DISABLED_DeleteTest2`，另有 3 个新增测试：`DeleteRebalanceSmallPages`、`DeleteRebalanceSmallBufferPool`、`DeleteRebalanceVariousOrders`。

相关回归构建及运行：

```bash
cmake --build build/p2-agent-asan --target \
  b_plus_tree_insert_test b_plus_tree_split_regression_test b_plus_tree_page_test -j 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 ./build/p2-agent-asan/test/b_plus_tree_insert_test
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 ./build/p2-agent-asan/test/b_plus_tree_split_regression_test
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 ./build/p2-agent-asan/test/b_plus_tree_page_test
```

| 测试目标 | 结果 |
| --- | ---: |
| `b_plus_tree_delete_test --gtest_also_run_disabled_tests` | 5/5 通过 |
| `b_plus_tree_insert_test` | 4/4 通过 |
| `b_plus_tree_split_regression_test` | 2/2 通过 |
| `b_plus_tree_page_test` | 6/6 通过 |
| 修改文件 `cpplint` 检查 | 通过 |

`clang-format` / `clang-tidy` 未运行：当前构建容器未安装对应可执行文件。并发/TSan 测试未作为本任务验收项运行，需待 5 号接入并发锁后由团队统一联调。项目根目录另附 `run_member3_tests.sh`，可一条命令构建并运行上述四个测试目标。

## 问题与修复

- **最终删除后 `IsEmpty()` 仍为 false。** 原因是叶子页下溢时，若父内部页只有这一个孩子，旧逻辑直接返回，没有删除空叶子并向上处理空内部页。修复后：空叶子从父页移除并回收，内部页空节点继续向祖先传播；根页按 0/1 个孩子分别清空或收缩。
- **不能把非空的下溢叶子直接删除。** 当叶子容量和内部页容量不同、父页只有一个孩子时，叶子可能仍有记录。修复逻辑保留该叶子，并在最小键变化时更新祖先分隔键，避免误删剩余数据。
- **空树重新插入时 Header Page 记录可能不更新。** 树清空后索引名称记录仍存在，直接 `InsertRecord` 会因重名失败。`UpdateRootPageId` 现在在插入记录失败时回退到 `UpdateRecord`，并在更新记录不存在且根页有效时补建记录；新增测试验证空树、重新插入、再次清空的根页元数据。

## 本人贡献与答辩

- `src/storage/index/b_plus_tree.cpp`：实现删除、最小键传播、叶子/内部页借位与合并、废页回收、根收缩、空树和 Header Page 根记录同步。
- `test/storage/b_plus_tree_delete_test.cpp`：保留并显式运行原有禁用测试；新增小页面、多种容量/顺序矩阵及 4-frame buffer pool 回归。
- `reports/p2/parts/03-delete.md`：记录实现方案、问题根因与实际测试结果。

关键不变量：内部页 `KeyAt(0)` 始终是无效哨兵；`KeyAt(i)` 表示第 `i-1` 与第 `i` 个孩子之间的分隔键；借位/合并后所有移动孩子的 `parent_page_id` 必须指向新父页；叶子合并后 `next_page_id` 链必须保持有序；根页 ID 变化必须同步 Header Page。


## 2026-12-08 组长并发集成（何佳绮）

PR 最初的整文件版本基于旧树实现。集成时保留现有查询、插入、迭代器和页面级锁，以成员三的借位、合并与根收缩规则接入 `Remove`，避免覆盖 #6/#8 的交付。

当前实现采用自顶向下准备：下行前为最小占用的孩子借位或合并，保证本层删除不会继续向已释放祖先传播。父页和孩子由 DELETE context 持写锁，兄弟锁使用 TryFetchPage；横向冲突释放本次 context 后重试。内部搬移同时修正孩子父指针，叶子合并接续 next 链，移除引用后登记废页回收。分隔键保留有效路由下界，无需删除最小键后重新获取已释放祖先。

根收缩／清空保持根入口写锁，Header Page 只在结构处理结束后取锁更新；空树重插更新现有索引记录，防止重复名称。`KeepOnly` 释放准备完成后的祖先和兄弟，保留当前孩子；根变化尚未发布时继续持有根入口。

实际新增 `test/storage/b_plus_tree_delete_integration_test.cpp`，共 7 项：容量／删除顺序矩阵、多层最小容量边界、删空重插及唯一 header 记录、随机混合操作与独立 set 对照、并发删插与稳定点查、并发重复删除、删除期间扫描。每次静态核对包含剩余记录、父指针、容量、统一叶深、分隔范围、叶链及 pin 归零。

本机 Debug ASan 与 TSan 的 7 项新测试各重复 20 轮通过；原删除测试显式启用后 2/2 通过，原并发插入／删除／混合测试 5 项各重复 20 轮通过，完整迭代器 10/10 通过。ASan 下锁基础 12 项、原并发集成 6 项、P1 48 项也通过。原 contention 基准完成一次；它是计时基准，不单独作为正确性依据。Linux Clang 14 ASan/TSan 由本 PR 的 CI 再验收。


Linux 首轮完整 TSan 在连续销毁／创建测试树时报告锁序环：前一棵树根入口、回收锁与后一棵树缓冲池互斥锁复用了相邻栈地址。`ReaderWriterLatch` 改用显式 pthread_rwlock_init/destroy 生命周期，保持原读／写和 try 接口；没有关闭死锁检测或屏蔽报告。该修正仍由完整 ASan/TSan 重复 CI 验证。


随后“删空重插”回归暴露同一 buffer frame 先后承载不同层级节点时仍沿用旧页锁生命周期。Page::ResetMemory 现在在 BufferPoolManager 独占未 pin 帧时重新初始化原生读写锁，使锁生命周期随逻辑页重分配；始终先解锁再 Unpin，未修改 P1 的替换或映射算法。完整 P1 与并发回归再次执行。


最终源提交 `4e6d856` 已通过 Linux Clang 14 [基础回归](https://github.com/milaqihe/bustub-initial/actions/runs/48008339075)及[完整 ASan/TSan 重复回归](https://github.com/milaqihe/bustub-initial/actions/runs/48008339082)，保留死锁检查；每种 sanitizer 的四组重复目标合计 600 次。合并时只补充团队状态和验证链接。
