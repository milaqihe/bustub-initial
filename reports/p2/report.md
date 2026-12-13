# 数据库 Project 2 实验报告

**B+ 树索引：从单线程结构到页面级并发。** 本组在已完成的 P1 Buffer Pool Manager 上实现唯一键索引，覆盖课程两个 Checkpoint：页面与查询／插删，以及迭代器与并发。最终代码、报告和截图统一提交至仓库 `main`。

![总体架构](assets/architecture.svg)

[交互式逐步演示](index.html)（下载仓库后打开） · [验收记录和截图](acceptance.md) · [源码仓库](https://github.com/milaqihe/bustub-initial)

## 1. 目标与交付

| 能力 | 最终行为 | 证据 |
| --- | --- | --- |
| 页面 | 内部页路由，叶子页 Key → RID，有序 next 链 | 页面 6 项与树状态图 |
| 查询与插入 | 点查、唯一键拒绝、连续分裂、新根 | 插入 4 项与分裂回归 3 项 |
| 删除 | 借位、叶子／内部合并、根收缩、删空与重插 | 原删除 2 项与新增集成 7 项 |
| 扫描 | Begin/Begin(key)/End，跨叶子顺序扫描，明确资源归属 | 迭代器完整 10 项 |
| 并发 | 页面级读写锁、安全孩子释放祖先、冲突重试与延迟回收 | 锁 12 项、原并发 5 项、并发集成 6 项 |

统一 P2 验收为 **55 个不同用例**。并发／删除四组在 ASan、TSan 各重复 20 轮，为 **600 次／种 sanitizer**；P1 原有与质量回归 **48 项**。数量口径、实际环境和运行记录见第 8 节与验收文件。

## 2. 环境、依赖与公共接口

推荐 Ubuntu 22.04、Clang 14、CMake 3.31.10、C++17；本机补充验证为 macOS 26.4 arm64、AppleClang 21、Debug。Linux CI 分开使用 AddressSanitizer 和 ThreadSanitizer，不混用构建目录。

页面从 P1 BufferPoolManager 的 NewPage/FetchPage 获取；树不自行分配大块节点内存。Page 提供 latch、pin、dirty；节点类型解释 Page::GetData() 的内容。移动子页要同步父号，更新根要同步 Header Page。

- GetValue 命中返回 RID，缺失返回 false；Insert 重复键返回 false 且保留旧值。
- 公共 FindLeafPage/FindLeafPageRead 返回 pin + 读锁；调用方先 RUnlatch 再 Unpin。
- 写路径通过 BPlusTreeLatchContext 持有页；不能在公共读锁入口返回的页上直接修改。
- Begin/Begin(key) 把叶子的 pin 与读锁交给迭代器；End 不持资源。

## 3. 页面布局与不变量

内部页 size 是孩子数，第 0 个 key 为无效哨兵，第 0 个 child 有效；其余分隔键决定孩子的路由范围。叶子页 size 是 Key/RID 条目数，额外保存 next_page_id。

非根 min_size=max_size/2；根叶至少 1 条，内部根至少 2 个孩子。max_size 为物理硬容量。内部页满后新增目录项先进入临时数组，均分后写回两页，避免数组越界。

Leaf 的 Init、Lookup、KeyIndex、GetItem、Insert、RemoveAndDeleteRecord，以及各搬移方法维护排序与叶链。Internal 的 Lookup、PopulateNewRoot、InsertNodeAfter、Remove 与搬移方法维护目录。详见[成员一说明](parts/01-pages.md)。

## 4. 查询、插入和多层分裂

查询沿分隔键下行到叶子。非满页直接插入；满叶触发分裂，将右页最小键作为新目录边界，父页满则继续向上，必要时创建新根。分裂前预分配需要的新页，资源不足时明确失败并回收未发布页，既有记录保持可读。

实际演示使用叶容量 3、内部容量 4。插入 20、10、30 后仍是单叶；插入 40 首次分裂；插入 70 后树高达到 3；插入至 100 共 10 条记录。再次插入 30 被拒绝。

![第一次分裂](assets/tree-first-split.svg)
![完整多层树](assets/tree-full.svg)

图中 Internal 的键是路由边界，数据条目仅在 Leaf。绿色虚线为真实 next 链。详见[成员二说明](parts/02-search-insert.md)。

## 5. 删除与再平衡

删除采用自顶向下准备最小占用孩子：兄弟足够则借位，否则合并。准备后再下行，当前删除不向已经释放的祖先传播。叶子搬移更新父分隔键；内部搬移同时修正孩子父页号；合并移除父目录项并接续叶链。

路由分隔键可以保留合法下界，不要求每次普通删除后都等于存活子树的当前最小键。结构测试核对每个键落在正确路由区间内。

演示从完整 10 键树依次删除 20、10、30、40、50……。删除 20 后发生合并，叶页 8→7；删除 50 后根收缩，树高 3→2；删除至剩余 100 时成为单叶根；删去 100 后根号置 INVALID，重插 25 再建根。Header 同名记录更新而不重复创建。

![合并后的结构](assets/tree-merge.svg)
![根收缩](assets/tree-root-shrink.svg)
![删空重插](assets/tree-reinsert.svg)

[完整 23 步状态数据](assets/demo-trace.json)包含空树、重复键拒绝和中间状态，每步用 std::set 独立核对。详见[成员三说明](parts/03-delete.md)。

## 6. 迭代器与范围扫描

迭代器以 page_=nullptr 表示 End，保存叶页、槽位、BPM 和读锁状态。复制被禁止，移动转移资源所有权；析构、移动覆盖旧对象和进入 End 均先解锁再归还 pin。

Begin(key) 定位第一个不小于 key 的记录。演示 Begin(35) 在完整树上返回 40、50、60、70、80、90、100；空树与超过最大键返回 End。跨页先 Fetch 下一页并 TryRLatch，成功后释放旧页；冲突释放资源并抛出 ScanConflictException，由调用方重启。

解引用返回当前叶槽位的 const 引用，在递增、析构或释放页面后不能继续使用。扫描保证完成路径有序、无重复与稳定键完整，不提供事务快照隔离。详见[成员四说明](parts/04-iterator-quality.md)。

## 7. 页面级并发控制

```mermaid
flowchart LR
    A[进入根并获取操作锁] --> B[先锁住子页]
    B --> C{子页对本次操作安全?}
    C -->|是| D[释放祖先和根入口]
    C -->|否| E[保留必要路径 / 结构准备]
    D --> F[在当前页继续]
    E --> F
    F --> G[标 dirty / 更新目录与叶链]
    G --> H[先 unlatch 再 Unpin]
```

Search 取得子页读锁即可释放祖先；Insert 在 size<max 时安全；Delete 在 size>min 时安全，根按独立标准处理。Transaction 的 page set / deleted page set 记录本次持锁页和废页，每个并发操作使用独立事务。

兄弟获取与跨页扫描采用 no-wait，冲突重试。活动迭代器期间的嵌套读取同样避免持叶子等待祖先。Header 先预留 pin，最后才取锁发布根；更新后不再获取树页锁。页锁的原生生命周期随未 pin 帧的逻辑页重分配而重建，完整 TSan 保留死锁检测。

普通操作进入安全子树后释放根入口，不以整树大锁覆盖所有操作。详见[成员五说明](parts/05-concurrency.md)。

## 8. 测试方法与结果

| 测试目标 | 用例数 | 方法 |
| --- | ---: | --- |
| b_plus_tree_page_test | 6 | 页内原语、根容量边界 |
| b_plus_tree_insert_test | 4 | 插入、点查、规模、多层分裂 |
| b_plus_tree_split_regression_test | 3 | 父指针、容量 2、90 组容量／顺序矩阵 |
| b_plus_tree_delete_test | 2 | 显式启用课程原删除用例 |
| b_plus_tree_delete_integration_test | 7 | 多容量删除、随机 set 对照、并发删插／扫描、根与资源 |
| p2_quality_iterator_test | 10 | 空树、单／多页、各类起点、删除后叶链 |
| b_plus_tree_latch_test | 12 | 安全路径、事务集合、根保护、嵌套读取与资源 |
| b_plus_tree_concurrent_test | 5 | 原并发插入、删除与混合 |
| b_plus_tree_concurrent_integration_test | 6 | 实际并发、扫描与资源失败 |
| **P2 不同用例总计** | **55** | **全部通过** |

四组重复目标 12+5+6+7=30 项，每组 20 轮，ASan 与 TSan 分别 **600 次通过**。P1 **48/48**，完整迭代器 **10/10**；原 disabled 删除通过显式参数运行，不把零执行算作通过。Clang 14 格式、完整 P2 clang-tidy、19 源文件提交包和可执行演示均纳入最终 CI。

独立判断使用 std::set、键值查回、父指针、路由范围、统一叶深、容量、叶链、Header 唯一根记录与 pin 归零。并发负载覆盖真实多线程，而非只验证锁包装类。

竞争基准使用 32 线程并记录原始时间；它是计时证据，正确性由上述独立断言核对，不把单次比值写成性能优势。原 benchmark2 为扩展可选基准，默认未启用，不计入 55 项功能用例。

![P2 功能验收](assets/02-p2-functional.png)
![TSan 重复验收](assets/04-tsan-stress.png)

全部截图、环境、可复现命令及 CI 链接见 [acceptance.md](acceptance.md)。

## 9. 审阅中定位并修复的问题

| 问题 | 根因与修复 | 回归 |
| --- | --- | --- |
| 内部根分裂后新非根页占用不足 | 根 min_size 固定为 2；改按 size/2 切分 | 内部根分裂 3+3 用例 |
| 小缓冲池搬移后父指针错误 | 页面释放与孩子元数据修复顺序不完整 | 容量／顺序矩阵和资源回归 |
| 迭代器夹具首次插入卡住 | 未预留 Header 第 0 页 | 10 项迭代器测试 |
| Header 与树页的锁序环 | Header 过早持锁；改最后发布 | Linux TSan 重复测试 |
| 活动迭代器嵌套读取等待祖先 | 持叶子读锁再等待根；改为 no-wait 冲突重启 | NestedReadsDoNotWaitForRootWhileHoldingIteratorLeaf |
| 跨树与帧复用的锁生命周期混用 | 显式创建／销毁读写锁，未 pin 帧重分配时重置 | 删空重插和完整 TSan |
| 静态检查诊断 | 静态变量命名与页号参数表达不清 | Clang 14 完整 P2 clang-tidy |

## 10. 五人分工与源码定位

| 成员 | 主要贡献 | 代码与提交 |
| --- | --- | --- |
| 吴佳忆 / wjy676 | 公共页、叶子、内部页与原语 | storage/page/b_plus_tree_*，#7 |
| 梁怡莲 / yawyhdhdn | 点查、插入、分裂与建根 | BPlusTree 的查询与插入路径，#9 |
| 肖子瑞 / xxz00z | 删除、借位、合并与根收缩规则 | BPlusTree::Remove，#10 |
| 吴雅卓 / WUCROW2006 | 迭代器、10 项边界用例、独立验收与原始截图 | index_iterator、test/p2_quality，#6/#11 |
| 何佳绮 / milaqihe（组长） | 页面级并发、审阅集成、锁序／资源修复、独立回归、最终报告与可视化 | b_plus_tree_latch、并发／删除集成测试、CI、p2_demo，#8 与最终集成 |

各成员原始提交与组长集成提交均保留。页面与结构算法在课程框架上实现，复用第一轮 BufferPoolManager；最终图像来自本仓库真实运行，操作序列、环境和执行数量可由代码重现。
