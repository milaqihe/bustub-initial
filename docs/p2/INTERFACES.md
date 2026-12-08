# 本分支的并发交接状态

当前为成员五 #8 并发联调分支：GetValue、Insert、多层分裂、Begin 和 IndexIterator 已接入页面锁。公共 FindLeafPage/FindLeafPageRead 返回读锁＋pin，先 RUnlatch 后 Unpin；写操作使用类内 context 重载。

公共 project2 当前保持单线程基线，成员三从它继续实现删除；下文记录单线程交接，切到本并发分支时以 [锁约定](contracts/05-concurrency.md) 的资源归属为准。成员五在成员三提交后负责适配 Remove 的写锁与回收。

# P2 文件归属与接口交接

此文件记录当前 project2 单线程共同基线。页面 #7 与查询／插入 #9 已集成，3/4 号按本页契约继续开发；并发 PR #8 尚待后续联调接入。

## 共享文件按函数归属

| 方法或逻辑 | 初始实现负责人 | 后续对接 |
| --- | --- | --- |
| 三个 Page 类的 Init、元数据 getter/setter、KeyAt/ValueAt、next_page_id | 1 | 2/3 提出插入、删除、搬移辅助方法需要；由 1 统一维护页面文件 |
| BPlusTree 构造、IsEmpty、GetRootPageId、公共找叶子页方法 | 2 | 3/4 复用；5 设计并发版遍历和根页保护 |
| GetValue、Insert、分裂、新根与向父节点插入 | 2 | 1 提供页面原语；5 加锁改造 |
| Remove、借元素、合并、根收缩及待删除页处理 | 3 | 复用 2 的查找；5 加锁改造 |
| Begin()、Begin(key)、End() 及 IndexIterator | 4 | 使用 1 的叶子 next 链和 2 的定位；与 5 对齐扫描持锁策略 |
| 读写锁、安全节点判断、事务页集合、释放与删除顺序 | 5 | 和 2/3/4 共同确认对现有方法的改动 |
| 构建、CI、打包与公共接口文档 | 1 | 与组长、4 号验收对接 |

`FindLeafPage(key, leftmost)` 已作为 public 方法提供。当前单线程版本返回已 pin、未加锁的叶子页；空树返回 nullptr；调用方负责 Unpin。3/4 号复用它，不另写下行遍历。

## 页面约定

- 当前类为 `BPlusTreePage`、`BPlusTreeInternalPage`、`BPlusTreeLeafPage`，均使用 BufferPoolManager 取得的 Page 数据区。节点不是单独 `new` 出来的树对象。
- 内部页第 0 个 key 无效，但第 0 个 child page_id 有效；内部页 size 的计数含义必须与定位、分裂、借元素和合并一致。
- 叶子页保存 `KeyType → RID`，通过 `next_page_id_` 形成单向链；不要按教程泛化图擅自改成另一种布局。
- 内部页和叶子页的 `max_size` 可以不同。1/2/3 需确定各自的满页、最小占用、根页例外，以及分裂/合并前后的 size，写入本页后统一使用。
- 页面搬移后，负责该次树操作的 2/3 号维护被搬移孩子的 parent_page_id；辅助函数若承担此操作，需明确标注。
- 页内辅助方法与树层操作分开：页内方法操作布局与键值，树层负责 Fetch/New、pin、dirty 与页面锁。

## 树与根页

- 保留现有 `GetValue`、`Insert`、`Remove`、`Begin`、`End` 签名及 transaction 参数。
- 只支持唯一键：重复 Insert 返回 false，不能像 P1 哈希表那样覆盖成另一条记录。
- 2 号负责首次建树、分裂升根；3 号负责删空和根收缩。root_page_id 变化时调用现有 `UpdateRootPageId`，保证 header 页中的记录同步。
- comparator 的返回值决定键的相对顺序，不把 GenericKey 当成整数直接比较。
- 每次 Fetch/New 取得的 pin 必须有对应释放；修改过的页面在 Unpin 时保留 dirty。是否持锁、由谁解锁和释放 pin 要在辅助方法注释中写清。

## 迭代器与并发

- `Begin(key)` 定位第一个不小于 key 的键；测试包含 key 不存在、位于两页之间、大于最大值和空树的情况。
- IsEnd 表示越过最后一个有效元素的结束态，不是“正好指向最后一项”。`operator*`、`operator++`、相等/不等比较围绕同一结束态定义。
- 4 号定义迭代器拥有的页面 pin/读锁、跨页释放和析构行为；复制/移动语义也要明确，避免重复释放。
- 5 号在 `Page` 上获取读写锁；transaction 的 `GetPageSet` / `AddIntoPageSet` 跟踪路径页，`GetDeletedPageSet` / `AddIntoDeletedPageSet` 跟踪待删除页。
- 先获取子页锁，再按安全条件释放祖先；修改根页需独立协调根页入口保护。页面先 unlatch 再 unpin。
- 5 号和 4 号共同确定迭代器扫描与兄弟节点合并的锁顺序，按教程处理叶链横向访问，验证不发生循环等待。

## 第一次接口 PR 需要补充

| 约定 | 填写人 | 当前状态 |
| --- | --- | --- |
| Page 的定位、插入、删除、搬移辅助方法签名与 size 规则 | 1，和 2/3 确认 | 已集成；max_size 为硬容量，内部页 size 为孩子数 |
| 公共找叶子页方法 `FindLeafPage` | 2，和 3/4/5 确认 | 已定稿：`Page *FindLeafPage(const KeyType &key, bool leftmost = false)`；返回已 Fetch 且已 Pin、未加锁的叶子页；空树返回 `nullptr`；调用方负责 `UnpinPage`；`leftmost=true` 时忽略 key、沿第 0 个孩子下行（供 `Begin()` 使用） |
| 迭代器构造、结束态、复制/移动及页面资源归属 | 4，和 5 确认 | 待实现前确定 |
| 根页保护、操作类型和安全节点判定 | 5，和 2/3/4 确认 | #8 已提供基础设施，待后续并发接入 |
