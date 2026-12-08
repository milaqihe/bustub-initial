# 任务 5：页面级并发控制

- 姓名 / GitHub：何佳绮 / `milaqihe`。
- 开发分支：`p2/05-concurrency`；PR 目标：`project2`。
- 本轮日期：2026-11-30。
- 当前交付：并发基础设施、带锁查询、接口交接、独立基础测试。整树插入/删除/扫描联调待对应成员实现后继续。

## 设计与实际实现

新增 `src/include/storage/index/b_plus_tree_latch.h`：

- `BPlusTreeLatchState`：根入口读写锁和待删除页回收集合。
- `BPlusTreeLatchContext`：操作级页面资源管理，使用传入 Transaction 的页面集合与删除页集合；省略 transaction 时使用局部事务。
- 查询采用读锁耦合；写遍历保留不安全祖先，在子页安全后释放祖先和根入口。
- 插入安全条件保守采用 size < max_size - 1；删除使用 size > min_size，根页最小值分叶子 1、内部 2。
- 同一 context 已持有的页面复用，不再次获取相同的锁或 pin。
- 所有退出路径按 unlatch → Unpin 释放，dirty 标记随对应页释放传给缓冲池。
- 页面回收在引用移除、持锁页释放后进行；遇到仍有外部 pin 的页保留到后续操作重试。
- 横向兄弟锁采用 TryFetchPage，取不到即退出并重试本次操作；Page 与 ReaderWriterLatch 已补 Try 接口供扫描协作。

`b_plus_tree.cpp` 已实现带读锁的 GetValue、FindLeafPage、IsEmpty 和 GetRootPageId，以及类内写遍历重载和受根入口写锁约束的 SetRootPageId。Header 元数据修改持有 header 写锁。

现有 Insert/Remove/Begin/IndexIterator 算法由成员二、三、四继续完成，本轮保留其归属。接入方式见 [锁约定](../../../docs/p2/contracts/05-concurrency.md)。新增头文件及两处共享头文件已加入 P2 打包清单，避免提交包遗漏依赖。

## 具体示例与图

```text
查询：根入口 RLock → 根页 RLatch → 释放根入口
      → 子页 RLatch → 父页 RUnlatch/Unpin
      → 叶子 Lookup → 叶子 RUnlatch/Unpin

写入：根入口 WLock → 根页 WLatch → 子页 WLatch
      → 子页安全：释放祖先及根入口；不安全：保留祖先
      → 叶子/父页修改并 MarkDirty → 析构释放路径
```

独立测试建立一个内部根、左右两片叶子，键分别为 {10,20}、{50,60}。两个写线程分别对左右叶子插入并删除临时键 30、70，六个查询线程持续验证固定键 10、60 的 RID。8 线程各运行 200 次，每轮共 1600 次操作。另有根号在两棵已初始化子树间发布、4 个查询线程并发读取的测试。

## 测试与实际结果

环境：macOS arm64，AppleClang 21，CMake 3.31.10，Debug。格式工具 clang-format 14。

本机 CMake 位于 `/Users/milah/Documents/个人/数据库实验/bustub_initial/.tools/bin/cmake`；以下命令用 cmake 表示它。

```bash
cmake -S . -B build/integration
cmake --build build/integration --target b_plus_tree_page_test b_plus_tree_latch_test -j 4
./build/integration/test/b_plus_tree_page_test
./build/integration/test/b_plus_tree_latch_test --gtest_repeat=20 --gtest_break_on_failure
cmake --build build/integration --target check-p1 -j 4

cmake -S . -B build/p2-tsan -DCMAKE_BUILD_TYPE=Debug -DBUSTUB_SANITIZER=thread
cmake --build build/p2-tsan --target b_plus_tree_latch_test -j 4
TSAN_OPTIONS=halt_on_error=1 ./build/p2-tsan/test/b_plus_tree_latch_test --gtest_repeat=20 --gtest_break_on_failure
```

| 项目 | 实际结果 |
| --- | --- |
| 页面原有 5 项测试 | 5/5 通过 |
| 新增内部根分裂回归 | 修复前失败，修复后通过；最终页面 6/6 通过 |
| 锁基础测试 ASan | 11 项 × 20 轮，共 220 次通过 |
| 锁基础测试 TSan | 11 项 × 20 轮，共 220 次通过，无 TSan 报告 |
| P1 回归 | 48/48 通过 |
| 本轮源码 clang-format 14 | 通过 |
| 原整树并发 5 项、contention | 未执行；Insert/Remove/Iterator 仍待成员实现接入 |
| clang-tidy | 本轮未声称通过；Linux 统一工具链检查待后续集成 |

新增 `.github/workflows/p2-concurrency.yml` 在远端分别以 Clang 14 + ASan/TSan 运行页面与锁基础测试；ASan 另执行 P1 回归。远端结果以 Actions 实际运行记录为准。

## 问题与修复

审阅 PR #7 时发现内部根页 MoveHalfTo 以 GetMinSize() 为切分位置。根的 GetMinSize() 固定为 2，容量 6 的满根会分成 2+4；升根后原根成为普通节点，size=2 低于 min=3。

新增 InternalRootSplitUsesHalfCapacity 用例，实际复现 2+4 及孩子偏移错误；改用 GetSize()/2 后分成 3+3，孩子边界和页占用断言均通过。此修复与页面模块一起集成，不改变成员一的原提交署名。

## 本人贡献与答辩

何佳绮本轮完成锁资源管理、带锁读遍历、写遍历锁路径、安全判断、根号保护、横向 no-wait 接口和延迟回收，编写 11 项独立测试及 ASan/TSan 工作流，并修正集成时发现的内部根分裂错误。

完整成员五验收尚需：成员二、三、四算法合入后，将写入/分裂/合并/迭代器接入 context，执行原整树并发测试、重复测试、TSan 和竞争测试。当前基础测试不能替代该阶段。


## 2026-12-06 最新基线同步

成员二 #9 已连同小缓冲池父指针修复合入 project2，成员三、四现在同步公共分支即可继续。#8 已合入同一基线并解决 b_plus_tree.h/.cpp 与 INTERFACES 冲突。

公共 FindLeafPage 保持 project2 的 pin、未加锁契约；Draft 的读锁入口明确命名为 FindLeafPageRead，现有读遍历资源测试同步使用这个入口。GetValue 的 Draft 读锁路径继续使用 context。当前 Insert 仍是成员二的单线程实现，尚未接入写锁，因此 #8 继续保留 Draft，不能据此声称整树已支持并发写入。

## 2026-12-08 实际并发接口接入

何佳绮已把成员二 Insert 与成员四迭代器接入页面级并发控制：实际 GetValue/Insert/Begin、根号与 header、分裂传播、搬移孩子元数据、扫描跨页及资源释放均有锁保护。普通写入在安全节点释放祖先；满页分裂保留必要路径，先预分配分裂链；内部页缓冲合并待插入项后均分，容量 3 的 4 个孩子分为 2+2。

迭代器接管叶子读锁并在跨页／析构／移动覆盖时先解锁再 Unpin。跨页 no-wait 冲突抛出 ScanConflictException，资源释放后由调用方重启扫描。公共 FindLeafPage 在此并发分支返回读锁＋pin；project2 目前仍为单线程 pin-only 接口，完整接口见 contracts/05-concurrency.md。

新增 b_plus_tree_concurrent_integration_test 6 项：实际并发插入与稳定点查、重复键仅一个线程成功、扫描期间叶子分裂、迭代器移动释放旧读锁、跨页冲突明确抛出并释放 pin、三帧预分配失败保持既有记录并回收未发布页。数据完整性仍检查原键值、父指针、叶链和 header；并发版布局矩阵使用 64 帧，三帧情况单独验证明确资源错误，不再声称三帧足够保留整条写锁分裂路径。

本地 macOS arm64 / AppleClang 21 / Debug：

| 检查 | ASan | TSan |
| --- | --- | --- |
| 课程原并发插入 2 项 × 20 轮 | 40 次通过 | 40 次通过 |
| 独立并发集成／资源 6 项 × 20 轮 | 120 次通过 | 120 次通过 |
| 锁基础 12 项 × 20 轮 | 240 次通过 | 240 次通过 |
| 迭代器（不依赖删除）9 项 | 通过 | 通过 |
| 普通插入 4 项 | 通过 | 未另行重复 |
| 分裂布局／小容量边界／90 组矩阵 3 项 | 通过 | 未另行重复 |
| P1 回归 48 项 | 通过 | 未另行重复 |

因此每种 sanitizer 的三组并发重复测试合计 400 次。删除、合并、删除混合、删除后扫描和 contention 尚待成员三实现；#8 以查询／插入／扫描阶段性交付合并；整个任务五仍需后续删除联调，不标记完整验收完成。远端 Linux Clang 14 结果以本次提交 Actions 为准。


Linux Clang 14 首轮 TSan 在“新页发布前先持 header 再阻塞获取根页锁、以后持根页再获取 header”处报告 lock-order-inversion。NewPage 返回的页尚未发布且由当前线程独占，因此改为 TryWLatch 并断言必须成功，明确该路径不应等待其他持锁者；保留 TSan 死锁检测和 halt_on_error，未添加 suppression。实际重跑结果见本修正提交的 Actions。


Linux 第二轮 TSan 发现活动迭代器持有叶子读锁时再次 Begin 会形成“根入口→叶子、叶子→根入口”的重入锁序环。Page 记录当前线程持有的页读锁数量；嵌套读取的根入口与下行页均改为 no-wait，冲突抛出 ScanConflictException，调用方释放已有迭代器后重试。持有页读锁时禁止直接进入写操作，避免自升级等待。新增 NestedReadsDoNotWaitForRootWhileHoldingIteratorLeaf，验证第二个 Begin、点查、根号／空树查询及写入都不会阻塞在忙碌的根入口，旧迭代器仍可用，最终 pin 与线程读锁计数归零。锁基础增至 12 项，因此每种 sanitizer 的三组重复测试合计 400 次。未关闭 TSan 死锁检查。


Linux 后续 TSan 在多层分裂中发现 header 写锁持有期间继续获取搬移孩子锁的顺序环。Header 改为分裂前只保留 pin、预留帧；新根发布时，所有树页的结构处理完成后最后获取 header 写锁，更新后不再获取新的树页锁。HeaderPin 的释放晚于 context，保持页面锁先释放、最后归还 pin。原数据完整性、资源及并发用例继续运行，未增加 suppression。


## 2026-12-08 删除并发集成完成（PR #10）

何佳绮审阅成员三删除 PR #10，保留已有并发查询／插入／扫描代码，移植借位、合并及根收缩规则并改为自顶向下准备孩子。最小占用的孩子先借位或合并，再释放祖先；兄弟页 no-wait，冲突重试；搬移孩子在写锁下修正父指针。根变化保留入口锁，header 最后更新；空树重插更新唯一索引记录。未使用整树锁覆盖所有操作。

新增删除集成 7 项并用独立 set、树结构和资源断言核对，覆盖多层借位／合并、删空重插、随机混合、并发删插、重复删除和删除期间扫描。本机 ASan/TSan 新增 7 项与原并发全部 5 项各重复 20 轮，完整迭代器 10 项、原删除显式启用 2 项均通过；ASan 锁基础 12 项、原并发集成 6 项和 P1 48 项通过。contention 计时基准完成一次。Linux Clang 14 的实际运行链接统一列在 [验收记录](../acceptance.md)。成员四继续进行独立完整验收与报告／截图汇总。


本轮 Linux TSan 进一步暴露连续销毁／创建树时原生读写锁地址复用造成的锁序历史混用。ReaderWriterLatch 保持原接口，改用显式 pthread_rwlock_init/destroy 生命周期，完整保留 TSan 死锁检查；Linux 事务头文件依赖的原 `<mutex>` 引入也保留。最终验收链接见上方验收记录。


删空重插还验证了 buffer frame 的重分配：Page::ResetMemory 在 BufferPoolManager 独占且 pin=0 时重建原生读写锁，清除旧逻辑页的锁生命周期。此步骤不更改 P1 的页表、替换或磁盘逻辑；既有先解锁后 Unpin 契约继续适用。完整 ASan/TSan 与 P1 回归对该版本重新执行。
