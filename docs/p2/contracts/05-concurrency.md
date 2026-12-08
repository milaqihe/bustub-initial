# P2 成员五：并发查询、插入与扫描交接

负责人：何佳绮（milaqihe）。开发分支 p2/05-concurrency，PR #8，目标 project2。

## 2026-12-08 交付范围

project2 已集成成员一页面 #7、成员二查询／插入 #9、成员四迭代器 #6 和本次 #8 并发查询／插入／扫描。成员三删除分支暂无实现提交。

#8 已在上述基线上接入实际 GetValue、Insert、多层分裂、Begin 和 IndexIterator 的页面级锁；已执行原并发目标的两项插入测试及独立并发插入／点查／扫描测试。Remove、删除借元素／合并、删除混合并发和竞争测试依赖成员三，尚未计为通过。#8 按查询／插入／扫描的阶段范围合并；成员五后续继续完成删除联调，不将整个并发任务标记为完成。

## 单线程历史版本与当前并发交付的接口

| 接口 | 2026-12-06 单线程历史版本 | 当前 project2（#8） |
| --- | --- | --- |
| FindLeafPage(key, leftmost) | 返回 pin、未加锁；调用方 Unpin | 返回 pin + 读锁；调用方先 RUnlatch 再 Unpin |
| FindLeafPageRead(key, leftmost) | 无此入口 | 显式读锁入口，与 FindLeafPage 相同 |
| 类内 FindLeafPage(key, context, leftmost) | 无此重载 | 页面资源由 context 持有；查询用读锁，修改用写锁 |
| Begin/Begin(key) | 迭代器持 pin | 迭代器接管叶子读锁及 pin，直到跨页或析构 |
| Insert | 单线程实现 | 写锁 crabbing；使用传入 Transaction 的持锁页集合 |

成员三现在基于 project2 的 DELETE context 入口完成删除和基础用例，成员五随后审阅并补充并发联调。不能在返回读锁的公共找叶子页上直接写入。

## 页面锁 context

`src/include/storage/index/b_plus_tree_latch.h`：

```cpp
BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, operation, transaction);
```

- 一个 context 对应一次树操作，同一 Transaction 不能同时用于多个线程；省略 transaction 使用本次操作的局部事务。
- CrabTo：先 Fetch 并加子页锁，再按安全性释放祖先和根入口。
- FetchPage：保留已持锁路径；同页直接复用，不重复 Fetch 或加锁。
- ReleasePage：结构父页仍持写锁时，释放已完成的子页；始终先 unlatch、后 Unpin。
- MarkDirty：修改页面后登记，释放时把 dirty 交给缓冲池。
- TryFetchPage：横向获取兄弟页只尝试锁，失败后退出作用域并从根重试，不能持目标叶子等待兄弟。
- RetirePage：先移除父页／叶链引用，再登记待回收页；析构释放所有页后回收，仍有外部 pin 的页保留到后续操作重试。
- NewPage 资源不足明确抛出异常，不将未插入或结构不完整伪装为成功。

安全条件与实际算法一致：查询取得子页读锁即可释放祖先；插入 size < max_size 时安全（只有插入前已满才向父层传播分裂）；普通删除 size > min_size，叶子根删除 size > 1，内部根删除 size > 2。

根入口只保护进入根与根号变化，取得安全页后释放，不是一把覆盖整次树操作的全局锁。新根通过 SetRootPageId 在根入口写锁下发布；header 在分裂前仅保留 pin，树页锁获取和结构处理完成后最后取 header 写锁，禁止持 header 锁继续取树页锁。

## 插入与多层分裂

1. 写锁遍历到叶子；重复键返回 false，普通插入修改叶子并 MarkDirty。
2. 叶子已满时，先沿保留的祖先路径确定需要分裂的层数，在改动原记录前预分配叶子兄弟、内部兄弟及必要的新根。预分配失败时回收尚未发布的新页，原记录不变。
3. 叶子布局使用成员一 MoveHalfTo，保持 next 链；祖先继续持锁，分隔键发布后才允许访问完成的子页。
4. 内部页把待插入分隔项与原孩子先合入临时数组，再均分写回两页，不越过页面硬容量。容量 3 时 4 个孩子分为 2+2，避免 1+3 形成细长树。
5. 完成的子页在结构父页写锁仍持有时释放；被搬移孩子逐个获取写锁、修改 parent_page_id、标 dirty、释放。已经持有的页复用，避免重复加锁。
6. 所有返回和异常退出由 context 统一释放 latch/pin，事务持锁页集合清空。

并发锁抓取需要保留不安全祖先及预分配页面，所需帧数随树高和分裂层数变化。布局与数据完整性回归使用足够帧；独立三帧资源测试验证分裂预分配明确失败、既有键值和 pin 仍正确、未发布页被回收。project2 单线程基线继续保留原三帧成功分裂回归。两种资源模型不混为同一通过结论。

## 迭代器与成员四的交接

保留成员四的结束态、禁止复制、移动语义及 pin 归属，新增：

- Begin 从读锁遍历取得叶子；迭代器构造时接管已经持有的读锁，不再重复 RLatch。
- 当前叶子的读锁覆盖解引用、读取 next 到离开该页。
- 跨页 Fetch 下一页后 TryRLatch；成功才释放旧页。失败则释放两页资源、迭代器转为空状态，并抛出 ScanConflictException，由调用方明确重启扫描，不能将冲突当成正常结束。
- 析构、移动赋值覆盖旧对象、进入 End 均先 RUnlatch，再 Unpin。
- 当前线程已有页读锁（例如一个活动迭代器）时，新的读取使用根入口／下行页 no-wait；冲突时释放已有迭代器再重试，不能带着叶子锁等待祖先。写入前先释放本线程已有迭代器；迭代器的持锁使用与销毁在同一线程进行。
- 扫描没有事务快照保证；并发插入时允许观察新记录，但完成的一次扫描应保持有序、无重复、既有稳定键不缺失。

## 成员三交接与剩余验收

成员三提交 Remove、借元素、合并、根收缩及基础用例后：

1. 成员五改为 DELETE context，安全节点释放祖先；父页复用、兄弟页 no-wait。
2. 先完成父页／叶链引用更新，再 RetirePage；根收缩／删空用 SetRootPageId。
3. 页内搬移不自行加锁或静默忽略孩子取页失败；孩子 parent_page_id 在写锁下统一更新。
4. 启用课程原并发删除、混合测试及成员四 DeleteKeepsLeafChainIntact，再做完整 TSan、重复测试和 contention。

这四步仍是后续工作。成员三同步当前 project2，即可使用已提供的 context 开始删除实现。
