# P2 成员五：页面锁与资源交接

负责人：何佳绮（milaqihe）。分支：`p2/05-concurrency`，合入目标：`project2`。

2026-12-06 已同步最新 project2：成员二的查询／插入 #9 已修正并合入公共基线，成员三、四可直接基于它继续开发。

#8 仍是并发联调 Draft：保留锁框架和带锁点查基础，普通 Insert/Remove/迭代器尚未完成并发接入，不能用于并发写入。公共 FindLeafPage 保持与 project2 一致的 pin、未加锁契约；新增明确命名的 FindLeafPageRead 供 Draft 读锁路径使用，不改变成员三、四当前基线。

## 已实现接口

`src/include/storage/index/b_plus_tree_latch.h` 提供：

```cpp
enum class BPlusTreeOperation { SEARCH, INSERT, DELETE };
BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, operation, transaction);
```

- 一个 context 对应一次树操作，传入的 transaction 不得同时用于其他树操作；省略 transaction 时使用本次操作的局部事务。
- `CrabTo(page_id)`：先 Fetch、加锁，再判断安全性，安全则释放祖先页和根入口锁，最后把新页加入事务页面集合。
- `FetchPage(page_id)`：保留祖先；已经持有的页直接复用，不重复 Fetch 或加锁。
- `TryFetchPage(page_id)`：横向页只尝试取锁，失败立即 Unpin 并返回 nullptr。调用方在任何修改前完成兄弟页取锁；失败后退出本次 context，从根重试。
- `NewPage(&id)`：创建、pin、写锁、标 dirty；调用方初始化页面。
- `MarkDirty(page)`：修改页面后调用；析构或释放祖先时写回 dirty 标记。
- `RetirePage(page)`：先在写锁保护下删除父页及叶链中的引用，再登记待回收页。
- 析构统一先 unlatch、再 Unpin。待删除页转入树级回收集合；若其他读者已解锁但尚未 Unpin，保留到后续操作重试，不丢失局部事务中的待删除记录。

`BPlusTree` 已接入：

```cpp
// 公共单线程基线：pin、未加锁；调用方 Unpin。
auto FindLeafPage(const KeyType &key, bool leftmost = false) -> Page *;

// #8 Draft 读锁入口：pin + 读锁；调用方 RUnlatch 后 Unpin。
auto FindLeafPageRead(const KeyType &key, bool leftmost = false) -> Page *;

// 类内供插入、删除复用，页面归 context 管理。
auto FindLeafPage(const KeyType &key, BPlusTreeLatchContext *context,
                  bool leftmost = false) -> Page *;

// 类内调用；必须仍持有根入口写锁，默认更新 header 中已有记录。
void SetRootPageId(page_id_t page_id, BPlusTreeLatchContext *context,
                   int insert_record = 0);
```

`GetValue` 的读锁覆盖定位和 Lookup；`IsEmpty`、`GetRootPageId` 通过根入口读锁取得快照。根入口锁只保护进入根和根号变更，安全子页取得锁后即可释放；不是整树操作锁。

## 安全节点条件

| 操作 | 条件 |
| --- | --- |
| 查询 | 已持有该页读锁即可释放祖先 |
| 插入 | `size < max_size - 1`，保守覆盖插入后达到容量即分裂的算法 |
| 普通节点删除 | `size > GetMinSize()` |
| 叶子根删除 | `size > 1` |
| 内部根删除 | `size > 2` |

max_size 是页面实际可存条目数（内部页为孩子指针数），页满后 Insert/InsertNodeAfter 不会增加 size。成员二需在此容量约定下分裂，不能假定存在 max_size+1 的溢出槽。内部页上提分隔键需要在 MoveHalfTo 清除右页第 0 个 key 前保存。

## 成员二接入

1. Insert 开头构造 INSERT context，再读取 root_page_id_，不要先调用 IsEmpty/GetRootPageId 导致重复获取根入口锁。
2. 空树时 context.NewPage，初始化叶子后调用 SetRootPageId(id, &context, 1)；后续根替换用默认参数更新 header。
3. 非空树调用带 context 的 FindLeafPage；修改过的叶、父、新页均 MarkDirty。
4. 分裂升根时根入口写锁应仍在；安全节点以下的修改不重新向已释放的祖先获取锁。
5. 原有单线程 GetValue/FindLeafPage 实现请与本分支版本合并，不覆盖读锁约定。

## 成员三接入

1. Remove 开头构造 DELETE context；使用带 context 的遍历，祖先路径在 transaction.GetPageSet() 中。
2. 兄弟页用 TryFetchPage，持有的父页直接 FetchPage 复用。兄弟取锁失败时先退出作用域，从根重试，不能持着目标叶子等待兄弟。
3. 完成借元素、合并后 MarkDirty 所有修改页；删除引用后 RetirePage；根收缩/删空通过 SetRootPageId 更新根号及 header。
4. 页面内部搬移函数本身不加锁。内部页搬移时传 nullptr，随后逐个用 context.FetchPage 锁住被搬移孩子，修正 parent_page_id 并 MarkDirty；已有路径页会自动复用。不要让页内 helper 在没有孩子写锁时修改 parent_page_id。#9 的 SetChildParent 是单线程 helper，不能不加修改地用于并发写入；并发版本须统一纳入 context，并在修改前满足所需帧数，不能沿用“持锁页先 Unpin”的单线程做法。

## 成员四接入

保留 #6 的结束态、移动语义、pin 归属。以下是并发阶段相对草案的变化：

1. 当前 project2 的 FindLeafPage(key, leftmost) 返回 pin、未加锁，先据此完成单线程迭代器。后续并发接入时统一改用 FindLeafPageRead，Begin/构造函数接管返回的读锁，不能再 RLatch 一次。
2. 当前页读锁贯穿解引用、读取 next 到离开该页；析构、移动赋值覆盖旧对象、进入 End 时，先 RUnlatch 再 Unpin。
3. 横向扫描：读取 next 时仍持当前页读锁；Fetch next 后用新增的 Page::TryRLatch。成功后释放旧页；失败则 Unpin next，并释放旧页及其读锁、转为结束态，抛出扫描冲突异常，由扫描调用方重新定位。不得把冲突伪装为正常扫描结束。
4. 兄弟页与扫描横向取锁均采用 no-wait，消除与删除反向取兄弟锁时的循环等待。无并发冲突时仍先取得下一页读锁再放开旧页。
5. 单页引用只在迭代器仍持有当前页时有效。扫描不提供事务快照保证。

## 联调验收

当前独立测试目标为 b_plus_tree_latch_test。完整 b_plus_tree_concurrent_test 仍依赖插入、删除和迭代器，不能用本轮基础测试替代。成员二、三、四提交实现后，由成员五接入上述 context，并执行原并发 5 项、20 轮重复、TSan 和 contention；成员四再做独立验收。
