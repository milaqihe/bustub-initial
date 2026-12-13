# 迭代器最终接口契约

状态：已实现并集成，成员四 PR #6/#11，成员五统一接入页面锁；以当前 main 源码为准。

| 项目 | 约定 |
| --- | --- |
| LeafPage::GetItem(int) | 返回 const MappingType&；叶子 Init 将 next 置 INVALID |
| FindLeafPage(key,leftmost=false) | 返回已 pin、已持读锁的叶子；空树 nullptr |
| Begin() / Begin(key) | 接管返回叶子的 pin 与读锁；按 KeyIndex 选择不小于起点的槽位 |
| End / IsEnd | page_=nullptr 为结束态，不持页面 |
| 解引用 | 返回 const 槽位引用，仅在当前迭代器仍持该页时有效 |
| 复制 / 移动 | 禁止复制；移动转移页面所有权，覆盖旧对象先释放旧资源 |
| 跨页 | 先 Fetch 新页，TryRLatch 成功后释放旧页；冲突释放资源并抛 ScanConflictException |
| 析构 / 结束 | 先 RUnlatch，再 Unpin |
| 删除协作 | 合并更新存活叶子的 next，去掉入边后登记废页，外部 pin 延迟回收 |
| 当前线程嵌套读取 | 已有页读锁时根入口与下行页均 no-wait；冲突释放迭代器后重试 |
| 当前线程写入 | 写前释放已有迭代器，避免读写自升级等待 |

扫描不是事务快照；完整扫描保持有序、无重复与稳定键完整。用例包括全部 10 项迭代器边界及独立并发扫描／资源回归，最终 [报告](../../../reports/p2/parts/04-iterator-quality.md) 和 [验收](../../../reports/p2/acceptance.md)给出实际结果。
