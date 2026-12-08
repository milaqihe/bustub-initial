# P2 当前接口与交接（2026-12-08）

公共 `project2` 已集成 #7 页面、#9 查询／插入、#6 迭代器、#8 并发查询／插入／扫描及 #10 删除集成。函数参数继续保持课程 API；资源归属以本页和 [锁约定](contracts/05-concurrency.md) 为准。

## 函数归属

| 逻辑 | 初始实现 | 当前维护／下一步 |
| --- | --- | --- |
| 页类型、size、max_size、页内增删与搬移 | 1 吴佳忆 | 页面接口由 1 号维护，移动孩子时树层负责锁和 parent_page_id |
| 查询、插入、分裂及建新根 | 2 梁怡莲 | 5 号已接入锁与事务页面集合 |
| Remove、借元素／合并、根收缩 | 3 肖子瑞 | #10 已合入；DELETE context 负责并发资源 |
| Begin/Begin(key)/End 与 IndexIterator | 4 吴雅卓 | 5 号已接入读锁生命周期；4 号继续独立验收与汇总 |
| 页面锁、根入口、资源释放、待删除回收 | 5 何佳绮 | 已交付查询／插入／删除／扫描与集成回归 |

## 页面约定

- 内部页第 0 个 key 无效，第 0 个 child 有效；size 为孩子数，max_size 为实际硬容量。叶子 size 为键值对数。
- 非根 min_size = max_size / 2；叶子根至少 1 项，内部根至少 2 个孩子。
- 不写 max_size+1 到页面数组。并发插入的内部页分裂先在临时数组合入新项，再均分并上提分隔键。
- 页面原语不自行加锁。树层负责 Fetch/New、锁、dirty 和孩子 parent_page_id；不能在获取孩子失败时静默跳过更新。

## 公共找叶子页与扫描

```cpp
// 返回已 pin + 已持读锁的叶子；空树返回 nullptr。
auto FindLeafPage(const KeyType &key, bool leftmost = false) -> Page *;
auto FindLeafPageRead(const KeyType &key, bool leftmost = false) -> Page *;
```

调用方必须先 RUnlatch，再 Unpin。`leftmost=true` 忽略 key，沿第 0 个孩子下行。写操作不得调用这个读锁入口后直接修改页面。

Begin 接管叶子的读锁与 pin，IndexIterator 在解引用、读取 next 期间保持保护；跨页先取得下一页读锁再释放当前页。横向取锁冲突时释放资源并抛出 ScanConflictException，不能将冲突伪装成正常结束。析构、移动赋值覆盖旧对象、进入 End 均先解锁再 Unpin。

## 删除写锁与再平衡

```cpp
BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_,
                             BPlusTreeOperation::DELETE, transaction);
Page *page = FindLeafPage(key, &context);
```

此重载是类内方法，页面写锁与 pin 由 context 持有；空树返回 nullptr，退出作用域自动释放。context 已持有根入口时，不再调用 IsEmpty/GetRootPageId 重复获取入口锁。

- 父页通过 context.FetchPage 复用持锁页；兄弟页用 TryFetchPage，不阻塞横向等待。
- 在修改键和布局前取齐重平衡需要的兄弟锁；失败后退出本次 context，从根重试。
- 修改页 MarkDirty；移除父页及叶链引用后 RetirePage；context 在释放全部锁和 pin 后回收。
- 根收缩和删空通过 SetRootPageId 更新根号及 header，保持根入口写锁。
- 当前 Remove 自顶向下准备最小占用孩子，借位或合并后 KeepOnly 释放祖先和兄弟；根变化时保留入口锁，全部树页获取完成后最后更新 header。原删除、并发混合和完整迭代器已启用；新增删除集成 7 项验证路由边界、父指针、叶链、根和资源。
