# 任务 2 · 查询、插入与多层分裂

负责人：梁怡莲（`yawyhdhdn`）；初始实现与报告见 [PR #9](https://github.com/milaqihe/bustub-initial/pull/9)。最终由组长接入页面锁与资源预分配，以下说明对应当前集成代码。

## 定位与唯一键

GetValue 从根沿 InternalPage::Lookup 下行，在叶子页 Lookup，命中返回 RID。Insert 复用定位路径，已有键返回 false，原值不被覆盖。空树由 INVALID_PAGE_ID 表示，首条记录创建叶子根并登记 Header Page 根记录。

公共 `FindLeafPage(key, leftmost=false)` / FindLeafPageRead 返回已 pin、已持读锁的叶子；空树返回 nullptr。调用方先 RUnlatch 再 Unpin。写操作使用类内 context 路径，避免读写锁升级。

## 分裂传播

1. 非满叶直接按序插入；满叶先确定保留路径上需分裂的层数。
2. 在修改已有记录前，预分配叶子兄弟、内部兄弟及必要的新根。资源不足明确抛出错误，回收未发布新页。
3. MoveHalfTo 分开原叶子，修复 next 链，新键落入正确一侧。
4. 父页未满时插入右孩子与分隔键。父页也满时，把原孩子与新目录项合入临时数组，按中点均分，再上提分隔键。
5. 逐个修正搬移孩子的父页号，标记 dirty；形成新根时，在根入口写锁下更新根和 header。

临时数组只暂存页内目录项；所有实际树节点均由 BufferPoolManager 分配。内部页容量 3 时，新增后 4 个孩子分为 2+2，避免写超物理容量或产生不平衡细长结构。

## 实际示例

叶容量 3、内部容量 4。按 20、10、30、40、50、60、70、80、90、100 插入。插入 40 首次分裂，插入 70 时树高变为 3；完成后根页为 P8，叶链含 8 页，保存 10 条记录。再次插入 30 返回 false。

![首次分裂](../assets/tree-first-split.svg)
![多层分裂](../assets/tree-full.svg)

## 测试与集成修复

原插入目标 **4 项**通过，包含点查、插入、规模及多层分裂；分裂回归 **3 项**通过，覆盖保留写锁路径下的父指针、内部容量 2 的路由边界、90 组容量／顺序矩阵。

早期小缓冲池版本存在内部搬移时父页号丢失问题，组长在 #9 审阅中修复。最终并发实现保留不安全祖先和预分配页面，需要足够帧；独立三帧资源回归验证“预分配失败明确报错、已有记录保持完整、未发布页回收”，不将它写成三帧成功分裂。

源码：`src/storage/index/b_plus_tree.cpp` 的 GetValue、FindLeafPage 和 Insert。复现目标：`b_plus_tree_insert_test`、`b_plus_tree_split_regression_test`；最终命令与结果见 [验收记录](../acceptance.md)。
