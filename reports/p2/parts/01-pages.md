# 任务 1 · 页面布局与页内原语

负责人：吴佳忆（`wjy676`）；实现见 [PR #7](https://github.com/milaqihe/bustub-initial/pull/7)。本文由组长根据已合入实现与测试归纳，页面实现贡献归属成员一。

## 页面组织

| 页面 | 元数据 / 数组 | 含义 |
| --- | --- | --- |
| BPlusTreePage | page_type、LSN、size、max_size、parent_page_id、page_id | 公共元数据；根由 parent=INVALID 判断 |
| InternalPage | `(separator_key, child_page_id)` 数组 | size 为孩子数；第 0 个 key 无效，child 0 有效 |
| LeafPage | `(key, RID)` 数组、next_page_id | size 为记录数；next 串起有序叶链 |

页面数据驻留在 P1 BufferPoolManager 返回的 Page 数据区。树层负责 Fetch、latch、dirty 和 Unpin；页内原语只维护数组与元数据。

## 容量与接口

非根页最小占用为 `max_size / 2`；叶子根至少一条记录，内部根至少两个孩子。`max_size` 是物理数组硬容量，分裂过程不把第 max_size+1 项写入页面。

叶子页提供 Init、KeyAt、GetItem、KeyIndex、Lookup、Insert、RemoveAndDeleteRecord，以及首尾搬移、MoveHalfTo、MoveAllTo。Init 把 next 置为 INVALID；分裂和合并维护后继链。

内部页提供 Lookup、PopulateNewRoot、ValueIndex、InsertNodeAfter、Remove、分裂和借位／合并原语。路由选择最后一个分隔键不大于查询键的孩子。KeyAt(0) 保留哨兵语义。

搬移孩子时，树层在对应页写锁下修正 parent_page_id；页面原语支持树层统一处理这一资源归属。

## 实际测试

`b_plus_tree_page_test` 共 **6 项通过**：元数据和根最小值；叶子排序、点查与 next；叶子分裂、借位与合并；内部页路由与孩子数组；内部页分裂与借位；内部根分裂按容量均分。

集成时发现内部根 GetMinSize 固定为 2，不能用它作为满页分裂位置。容量 6 时旧切分会产生 2+4，升根后原页低于非根最小值 3。组长补充回归并改用当前 size/2，得到 3+3；该修复与成员一原实现分别保留在提交记录。

![页间引用与叶链](../assets/tree-first-split.svg)

源码入口：`src/include/storage/page/b_plus_tree_*_page.h`、`src/storage/page/b_plus_tree_*_page.cpp`。统一复现：`cmake --build build/p2-asan --target check-p2`。
