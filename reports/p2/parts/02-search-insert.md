# 任务 2：单点查询、插入与分裂

- 姓名 / GitHub：梁怡莲 / `yawyhdhdn`。
- 开发分支：`p2/02-search-insert`。
- 对应 PR / 被测提交：PR #9（base 为 `project2`，https://github.com/milaqihe/bustub-initial/pull/9）；分支基线 `1cd6e7d`（已合并 1 号 页面模块），实现与报告提交为 `9f0c46f`。

## 设计与实际实现

### 负责的函数与接口交接

| 函数 | 位置 | 职责 |
| --- | --- | --- |
| `IsEmpty` | `src/storage/index/b_plus_tree.cpp` | 以 `root_page_id_ == INVALID_PAGE_ID` 判空树 |
| `GetRootPageId` | 同上 | 返回内存中的根页号 |
| `FindLeafPage` | 同上 | 从根下行定位叶子页，供 2/3/4/5 号共用 |
| `GetValue` | 同上 | 定位叶子页后页内查找，命中回填 RID |
| `Insert` | 同上 | 空树建根、重复键拒绝、叶满分裂、键值落入正确一侧 |
| `InsertIntoParent` | 同上 | 把分隔键与新页挂到父页；父页满则分裂并向上递归；无父页则建新根 |

公共遍历的接口约定（与 `docs/p2/contracts/04-iterator.md` 一致，已登记到 `docs/p2/INTERFACES.md`）：

```cpp
auto FindLeafPage(const KeyType &key, bool leftmost = false) -> Page *;
```

- 返回**已 `FetchPage`、已 Pin、未加锁**的叶子页；
- 空树返回 `nullptr`，不返回根页；
- 调用方负责 `UnpinPage`；
- `leftmost=true` 时忽略 key，沿第 0 个孩子一路下行（供 `Begin()` 使用）。

交接情况：3 号用它定位待删除叶子页；4 号 `Begin(key)` 用默认参数、`Begin()` 用 `leftmost=true`；5 号在它返回的页上加锁，并要求"先 unlatch 再 unpin"。当前单线程实现全程不加锁。

### 关键不变量

1. 根页判据是 `parent_page_id_ == INVALID_PAGE_ID`，不是比较页号；根叶最小 1 项、根内部页最小 2 个孩子、非根页最小 `max_size / 2`。
2. 内部页第 0 个 key 恒无效，第 0 个 child 恒有效；child `i` 对应的区间由 key `i` 分隔，查找返回"最后一个分隔键 ≤ key"的孩子。
3. 只支持唯一键：重复插入返回 `false`，不覆盖旧记录。
4. 每次 `FetchPage` / `NewPage` 取得的 pin 必须配平；改过的页在 `UnpinPage` 时传 `true`，只读的页传 `false`。
5. `root_page_id_` 每次变化都要调用 `UpdateRootPageId`：首次建树传 `1`（插入记录），之后根变化传 `0`（更新记录）。
6. 新挂到内部页上的孩子必须显式维护 `parent_page_id`（1 号的 `InsertNodeAfter` 不做这件事）。

### 插入主链

1. 空树：`NewPage` 建叶子页 → `Init(page_id, INVALID_PAGE_ID, leaf_max_size_)` → 写入首条记录 → `root_page_id_ = page_id` → `UpdateRootPageId(1)` → dirty 方式 `Unpin`。
2. 非空：`FindLeafPage(key)` 定位叶子页。先 `Lookup` 判重复键，命中则 `Unpin(false)` 并返回 `false`。
3. 叶子页未满（`GetSize() < GetMaxSize()`）：直接 `Insert` 后 dirty 方式 `Unpin`。
4. 叶子页已满：`NewPage` 建新叶 → `Init`（父页先取原叶子的父页号）→ 原叶 `MoveHalfTo` 搬走右半并自动接好 `next` 链 → 分隔键取 `新叶->KeyAt(0)` → 按 `comparator_(key, middle_key)` 决定写入左叶还是右叶 → 两页都 dirty `Unpin` → 调用 `InsertIntoParent`。
5. `InsertIntoParent`：父页为 `INVALID_PAGE_ID` 说明刚才分裂的是根，`NewPage` 建内部页 → `PopulateNewRoot` 直接得到 2 个孩子的根 → 更新 `root_page_id_` 并 `UpdateRootPageId(0)` → 修正两个孩子的父指针。
6. 父页存在且未满：`InsertNodeAfter` 插入新孩子，再显式把新孩子的父指针改成该父页。
7. 父页已满：`split_index = 父页->GetSize() / 2`，这个下标必须与 1 号 `InternalPage::MoveHalfTo` 的搬运起点用同一公式（根内部页的 `GetMinSize()` 恒为 2，但分裂仍按 size 均分），**在 `MoveHalfTo` 之前**取 `up_key = 父页->KeyAt(split_index)`（分裂后新页第 0 个 key 会被重置成空键）→ `MoveHalfTo` 把右半搬到新内部页 → 用 `new_internal->ValueIndex(old_page_id)` 判断旧孩子落在左页还是右页，把新孩子插到它后面，并修正新孩子的父指针 → 以 `up_key` 递归 `InsertIntoParent`。

## 具体示例与图

### 插入主流程

```mermaid
flowchart TD
    A([Insert key value]) --> B{root_page_id_ 是否为 INVALID_PAGE_ID}
    B -- 是 --> C[NewPage 建叶子页并 Init 为根]
    C --> D[写入首条记录 root_page_id_ 赋值 UpdateRootPageId 1]
    D --> Z1([dirty Unpin 返回 true])
    B -- 否 --> E[FindLeafPage 定位叶子页]
    E --> F{Lookup 命中}
    F -- 是 --> Z2([Unpin false 返回 false 重复键])
    F -- 否 --> G{GetSize 是否等于 GetMaxSize}
    G -- 否 --> H[叶子页 Insert 后 dirty Unpin]
    H --> Z3([返回 true])
    G -- 是 --> I[NewPage 建新叶 并 Init 与 MoveHalfTo]
    I --> J[分隔键取新叶 KeyAt 0 键值写入对应一侧]
    J --> K[InsertIntoParent 挂到父页]
    K --> L{父页是否已满}
    L -- 否 --> M[InsertNodeAfter 并修正新孩子父指针]
    M --> Z3
    L -- 是 --> N[先取 up_key 再 MoveHalfTo 分裂父页]
    N --> O[新孩子插入左页或右页 并修正父指针]
    O --> P{是否存在祖父页}
    P -- 否 --> Q[NewPage 建新根 PopulateNewRoot UpdateRootPageId 0]
    Q --> Z3
    P -- 是 --> K
```

### 连续分裂示例（leaf_max_size = 4，internal_max_size = 4）

依次插入 1..11，页号按 `NewPage` 的分配顺序：header 为 0，叶子页 1、2、4、5、6，内部页 3、7，新根 8。

| 步骤 | 操作 | 结构变化 |
| --- | --- | --- |
| 1 | 插入 1、2、3、4 | 叶 1 = [1, 2, 3, 4]，达到 `max_size` |
| 2 | 插入 5 | 叶 1 是根，按 `max_size / 2 = 2` 分裂：叶 1 = [1, 2]，叶 2 = [3, 4]，分隔键 3；5 ≥ 3 写入叶 2 → [3, 4, 5]；建根 3 = [叶 1, 3 → 叶 2] |
| 3 | 插入 6 | 叶 2 = [3, 4, 5, 6]，满 |
| 4 | 插入 7 | 叶 2 按 `GetMinSize() = 2` 分裂：叶 2 = [3, 4]，叶 3 = [5, 6]，分隔键 5；7 ≥ 5 写入叶 3 → [5, 6, 7]；根 3 = [叶 1, 3 → 叶 2, 5 → 叶 3] |
| 5 | 插入 8 | 叶 3 = [5, 6, 7, 8]，满 |
| 6 | 插入 9 | 叶 3 分裂：叶 3 = [5, 6]，叶 4 = [7, 8]，分隔键 7；9 ≥ 7 写入叶 4 → [7, 8, 9]；根 3 = [叶 1, 3 → 叶 2, 5 → 叶 3, 7 → 叶 4]，根达到 `max_size` |
| 7 | 插入 10 | 叶 4 = [7, 8, 9, 10]，满 |
| 8 | 插入 11 | 叶 4 分裂：叶 4 = [7, 8]，叶 5 = [9, 10]，分隔键 9；11 ≥ 9 写入叶 5 → [9, 10, 11]；父页 3 已满，`split_index = GetSize() / 2 = 2`，`up_key = KeyAt(2) = 5`；根 3 保留 [叶 1, 3 → 叶 2]，新内部页 7 = [叶 3, 7 → 叶 4, 9 → 叶 5]；建新根 8 = [3, 5 → 7] |

最终结构：

```mermaid
flowchart TD
    RR["内部页 8（根）<br/>分隔键 5"] --> R["内部页 3<br/>分隔键 3"]
    RR --> I7["内部页 7<br/>分隔键 7、9"]
    R --> L1["叶子页 1<br/>1、2"]
    R --> L2["叶子页 2<br/>3、4"]
    I7 --> L3["叶子页 4<br/>5、6"]
    I7 --> L4["叶子页 5<br/>7、8"]
    I7 --> L5["叶子页 6<br/>9、10、11"]
    L1 -. "next" .-> L2
    L2 -. "next" .-> L3
    L3 -. "next" .-> L4
    L4 -. "next" .-> L5
```

手算预期：`GetValue(1)`..`GetValue(11)` 全部命中且 RID 槽号等于键本身；键 5 再次插入返回 `false`；五个叶子的父页分别是 3、3、7、7、7；叶链顺序为 1 → 2 → 4 → 5 → 6。

### 小容量边界观察

`leaf_max_size=3, internal_max_size=3` 插入 30 个键时结果全部可查，但树形比默认容量下深得多。原因是 1 号 在 `ade83cf` 里把 `InternalPage::MoveHalfTo` 的起点从 `GetMinSize()` 改成 `GetSize() / 2`：内部页满 3 个孩子时按 1 + 2 切开，而非根内部页的最小占用是 `3 / 2 = 1`，于是一路可以维持"每层左侧只挂 1 个孩子"的形状，高度随之线性增长。默认容量（叶约 254、内部约 339）下按 `max_size / 2` 均分，不会出现这种情况，故仅作为容量过小时的边界现象记录，不视为缺陷。这一点也说明：树层取 `up_key` 的分裂下标必须与页内 `MoveHalfTo` 的公式严格同源，任何一侧改公式都会让分隔键错位。

## 测试与实际结果

- 环境：WSL2 Ubuntu 24.04，`clang-14` / `clang++-14` / `clang-format-14` / `clang-tidy-14`，Debug + AddressSanitizer，构建目录 `build/p2-asan`。
- 构建与运行命令：

```bash
cmake --build build/p2-asan --target b_plus_tree_insert_test -j 4
./build/p2-asan/test/b_plus_tree_insert_test
```

- 实际结果：4 项全部通过，总计约 0.80 s（合并 1 号 页面模块后重测）。

| 用例 | 来源 | 结果 | 覆盖点 |
| --- | --- | --- | --- |
| `InsertTest1` | 仓库原有 | 通过 | 升序插入 1..5 后逐键点查 |
| `InsertTest2` | 仓库原有 | 通过 | 降序插入 5..1 后逐键点查 |
| `ScaleTestC1` | 仓库原有 | 通过（约 774 ms） | 9999 个随机键插入与批量点查，`BufferPoolManagerInstance(5, ...)` 小缓冲池 |
| `MultiLevelSplitTest` | 本次新增 | 通过（约 15 ms） | `BPlusTree(..., 3, 3)`、缓冲池 20 页；插入 1..30、重复键 5 拒绝、多层分裂后逐键点查 |

- 静态检查：`cmake --build build/p2-asan --target check-clang-tidy-p2` 无告警；`clang-format-14` 已对三个改动文件执行，`clang-format-14 --dry-run --Werror` 无输出。
- 口径说明：`ScaleTestC1` 的第二阶段（`Remove` 全部键后重新插入）当前并未真正生效，因为 3 号的 `Remove` 仍是空实现，删除不生效，重新插入全部被判为重复键。该用例通过只能证明"插入 + 点查"正确，删除相关结论需等 3 号模块合入后重跑。

## 问题与修复

**问题 1：`LeafPage::Insert` 的返回值无法区分"重复键"与"页已满"**

- 现象：两个分支都返回当前 `GetSize()`，若按返回值判断成功与否，会静默丢数据。
- 根因：1 号的页内 `Insert` 用"返回当前 size"表达结果，重复键与满页时返回值与成功路径无法区分。
- 修复：`Insert` 中先用 `Lookup` 判重复键，再用 `GetSize() >= GetMaxSize()` 判满页，最后才调用页内 `Insert`，不依赖其返回值。

**问题 2：分裂后新孩子的父指针未更新，导致数据丢失**

- 现象：小容量用例中插入 30 个键后只查到 4 个叶子页的数据；`tree.Print` 显示叶子页 4 的父页为 6（正确），叶子页 5 的父页仍是 3（错误），而 5 实际挂在 6 下面；此后每次以页 5 为旧孩子调用 `InsertNodeAfter` 都因 `ValueIndex` 返回 -1 而静默失败，新建的叶子页被丢弃。
- 根因：1 号的内部页 `CopyNFrom` 会修正被搬走孩子的父指针，但 `InsertNodeAfter` 不会修正新挂入孩子的父指针；而新叶子页在 `Init` 时取的是"分裂前那个叶子的父页"，父页一旦分裂换页就跟不上。
- 修复：`InsertIntoParent` 在 `InsertNodeAfter` 之后 `FetchPage(new_page_id)` 并 `SetParentPageId` 为目标父页——父页未满时目标为 `parent_page_id`；父页分裂时用 `new_internal->ValueIndex(old_page_id)` 判断新孩子实际落入左页还是右页，取 `parent_page_id` 或 `new_internal_page_id`；随后 dirty `Unpin`。
- 回归：修复后四项用例全绿，`tree.Print` 中所有孩子的父页与实际挂载位置一致。

**问题 3：用例失败时的 LeakSanitizer 报告**

- 现象：用例失败时输出多条泄漏报告，指向 `DiskManager`、`BufferPoolManagerInstance`、`Transaction`。
- 根因：`ASSERT_EQ(rids.size(), 1)` 失败会立即从测试体返回，跳过末尾的 `delete` 与 `UnpinPage`，属于断言提前返回造成的假泄漏，并非代码泄漏。
- 处理：结构修复后用例通过，泄漏报告消失；测试保留 `ASSERT_EQ` 以保证查询失败时不会越界访问空的 `rids`。

**问题 4：合并 1 号 页面模块后，内部页分裂点公式变更导致 `up_key` 错位**

- 现象：把 `project2` 的最新提交合入后重跑，前三个用例仍通过，`MultiLevelSplitTest` 在 `GetValue` 处失败（`rids.size()` 为 0，部分键不可达）；把 `split_index` 误写成 `GetSize()`（漏掉 `/ 2`）时，重复键 5 的插入还会返回 `true`。
- 根因：1 号 的 `ade83cf` 把 `InternalPage::MoveHalfTo` 的搬运起点由 `GetMinSize()` 改为 `GetSize() / 2`；本任务仍按 `GetMinSize()` 计算。根内部页的 `GetMinSize()` 恒为 2，而 `internal_max_size = 3` 时她实际从下标 1 开始搬，`KeyAt(2)` 已落到无效键上，新根的分隔键比真实边界大一项，右侧子树整片不可达。
- 修复：`InsertIntoParent` 改为 `split_index = parent->GetSize() / 2`，与页内 `MoveHalfTo` 的起点严格同源；`up_key` 仍在该调用之前取，避免新页第 0 个 key 被重置。
- 回归：4 项用例全绿、无泄漏报告；`GetValue(1..30)` 全部命中，重复键 5 返回 `false`。

## 本人贡献与答辩

- `src/include/storage/index/b_plus_tree.h`：新增 `FindLeafPage`、`InsertIntoParent` 两个私有方法声明。
- `src/storage/index/b_plus_tree.cpp`：实现 `IsEmpty`、`GetRootPageId`、`FindLeafPage`、`GetValue`、`Insert`、`InsertIntoParent`，含叶子页与内部页分裂、向上递归、新根创建、`UpdateRootPageId` 调用与 pin/dirty 配对。
- `test/storage/b_plus_tree_insert_test.cpp`：新增 `MultiLevelSplitTest`，用小容量构造多层分裂与重复键场景。
- `docs/p2/INTERFACES.md`：登记 `FindLeafPage` 的签名、返回页状态、空树返回值与页面释放责任。

关键决定及理由：

1. 遍历只保留一个公共入口 `FindLeafPage`，避免 2/3/4/5 号各自实现互不兼容的下行逻辑；返回 pin 未释放的页，把释放责任显式交给调用方。
2. 重复键与满页分开判断，不依赖页内 `Insert` 的返回值，避免"重复"与"已满"混淆导致覆盖或丢数据。
3. 内部页分裂时先取 `up_key` 再 `MoveHalfTo`（页内实现会把新页第 0 个 key 重置为空键），且 `split_index` 取 `GetSize() / 2`，与 1 号 `MoveHalfTo` 的起点公式保持同源，避免合并期间公式不一致导致分隔键错位。
4. 分裂后显式修正新孩子的父指针，把 `INTERFACES.md` 中"页面搬移后维护 parent_page_id"的约定落实到代码。
5. 先做小容量用例（3/3 与 4/4）再跑 9999 键规模测试，使分裂、连续分裂与建新根在小规模内即可复现和验证。


## 2026-12-06 组长集成修正（何佳绮）

审计在三页缓冲池、叶子／内部容量 3/3 下复现：插入 6 后搬移孩子的父指针未更新，插入 7 返回 true，但此前的键 5 已不可达。根因是内部页分裂时 header、父页、新内部页同时占满三帧，页内 CopyNFrom 获取孩子失败后跳过元数据更新。

集成修复保留成员二的单线程插入算法：MoveHalfTo 只搬移布局，记录被搬移孩子，释放两片内部页的 pin 后逐个修复 parent_page_id；新挂入孩子和新根孩子采用同样明确的修复流程。实际 Fetch/New 资源失败抛出异常，不再跳过修复后报告成功。FindLeafPage 声明统一为 public，供 3/4 号复用。

新增 b_plus_tree_split_regression_test：三页缓冲池下插入 1..30 并持续查回所有已接受记录，以及 90 组页容量／插入顺序组合；检查重复键、父指针、页占用、叶链、header 根号和 pin 配平。该修正属于组长审阅与集成工作，成员二原有提交和贡献署名保留。
