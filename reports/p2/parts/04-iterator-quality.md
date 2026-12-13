# 任务 4：迭代器、独立测试与报告汇总

- 姓名 / GitHub：吴雅卓 / `WUCROW2006`。
- 开发分支：`p2/04-iterator-quality`，已由 PR #6 合入；验收分支 `p2/04-acceptance`。
- 对应 PR / 被测提交：接口约定与实现见 PR #6；本人提交 `3d36325`（代码）与 `1efe3b9`（报告）均已进入 `project2`。验收所测为集成分支 `project2`，顶端提交 `f7ca6fdd`。

## 设计与实际实现

### 1 状态表示

`IndexIterator` 只有三个成员。

| 成员 | 类型 | 含义 |
| --- | --- | --- |
| `buffer_pool_manager_` | `BufferPoolManager *` | 归还 pin 的入口，结束态为空指针 |
| `page_` | `Page *` | 当前叶子页，已 pin；为空即结束态 |
| `index_` | `int` | 当前槽位下标，取值 `[0, GetSize())` |

结束态用 `page_ == nullptr` 表示，不另设布尔标志。理由是三个约束同时被满足：结束态只有一个来源，判定只需一次指针比较；结束态不持有 pin，`End()` 可以直接返回默认构造对象而不访问缓冲区；两个结束迭代器的三个成员取值相同，因此彼此相等，`iter != tree.End()` 在遍历结束后自然成立。

不单独保存页号：页号可由 `page_->GetPageId()` 取得，另存一份会形成两个真值来源，移动与跨页递增时一旦遗漏更新就会出现页指针与页号不一致。

### 2 负责函数与位置

| 函数 | 位置 | 职责 |
| --- | --- | --- |
| 默认构造 | `src/storage/index/index_iterator.cpp:27` | 构造结束态 |
| 三参构造 | `src/storage/index/index_iterator.cpp:30` | 接管调用方传入的已 pin 页 |
| 析构 | `src/storage/index/index_iterator.cpp:34` | 归还 pin，对象回到无 pin 状态 |
| 移动构造 / 移动赋值 | `src/storage/index/index_iterator.cpp:42` / `:50` | 转移 pin 的所有权，源对象置空 |
| `IsEnd` | `src/storage/index/index_iterator.cpp:66` | 判断页指针是否为空 |
| `operator*` | `src/storage/index/index_iterator.cpp:69` | 断言语义、按叶子页类型取槽位引用 |
| `operator++` | `src/storage/index/index_iterator.cpp:76` | 页内递增、跨页跳转、收缩为结束态 |
| `operator==` / `operator!=` | `src/storage/index/index_iterator.cpp:107` / `:112` | 比较页指针与下标，后者取反实现 |
| `Begin()` | `src/storage/index/b_plus_tree.cpp:75` | 空树判定、沿第 0 个孩子下行、跳过空页 |
| `Begin(const KeyType &)` | `src/storage/index/b_plus_tree.cpp:119` | 内部页与叶子页两级二分，处理页间缝隙 |
| `End()` | `src/storage/index/b_plus_tree.cpp:188` | 返回默认构造的结束迭代器 |

头文件只做声明与成员定义，`operator==` 与 `operator!=` 由骨架中的头文件内联实现改为在 `.cpp` 中定义，与其余成员保持一致。

### 3 关键不变量

其一，一个迭代器最多持有一个页面的 pin。`Begin()` 下行时每取一子页立刻归还父页，因此下降过程中始终只有一页被 pin。

其二，跨页时先取新页再放旧页。顺序颠倒会让旧页的 pin 计数归零、被换出甚至回收，而新页尚未取得，此时迭代器既没有可读的页，也失去了恢复的线索。

其三，结束态与"未结束"之间没有中间状态。空页在递增与定位两条路径上都会被跳过，因此未结束的迭代器一定指向一个 `index_ < GetSize()` 的槽位，`operator*` 不会读到越界位置。

其四，复制被禁止、移动被允许。两个对象持有同一个 pin 时，各自析构会各归还一次，该页被提前允许换出，后续访问读到的是已被复用的内容且不会有断言触发。移动把三个成员整体转移并把源置空，保证一个 pin 只有一个所有者。

### 4 接口交接

| 依赖方 | 需要的接口 | 状态 |
| --- | --- | --- |
| 成员一（PR #7） | `auto GetItem(int index) const -> const MappingType &;` | 已实现，`return Array()[index];` |
| 成员一（PR #7） | 叶子页 `Init` 内置 `next_page_id_ = INVALID_PAGE_ID` | 已实现 |
| 成员二 | `FindLeafPage` | 本模块不调用，下降逻辑内联，避免合并顺序依赖 |
| 成员三 | 删除与合并后叶链完整，被释放页不再出现在链上 | 已列入接口文档待确认项 |
| 成员五 | 锁加在 `FetchPage` / `Unpin` 外层 | 已列入接口文档待确认项 |

`Begin()` 与 `Begin(key)` 不调用 `FindLeafPage`，代价是两个函数各有约 40 行相似的下行代码，收益是三人的分支可以任意顺序合并。提取公共方法留待全部模块合入后进行，属局部改动。

## 具体示例与图

以下示例取 `leaf_max_size = 3`、`internal_max_size = 4`，与测试 fixture 一致。

### 示例一：顺序插入 1 至 10 后的叶链

```
header page
   |
   v
internal page:  [ -, 7 ]
                 |      \
                 v       v
leaf [1,2,3] -> [4,5,6] -> [7,8,9] -> [10]
       next        next        next      next = INVALID
```

顺序扫描的预期结果：1, 2, 3, 4, 5, 6, 7, 8, 9, 10。

具体划页位置取决于分裂策略：满页再插入时，有的实现把后一半移到新页，有的把前一半留在原页。上面按"左页保留较少的一半"画出，实际划分以成员二实现为准。本模块的结论不依赖划分位置：只要页内键递增、页间由 `next` 串联，扫描结果与插入顺序无关。

### 示例二：`Begin(5)` 的定位过程

1. 根为内部页，有效键从下标 1 开始，二分比较 `KeyAt(1) = 7` 与 5，`7 > 5`，`child_index` 保持 0，走最左孩子。
2. 取到叶子页 `[1,2,3]`，在 `[0, 2]` 上二分找第一个不小于 5 的键，未命中，`index` 停在 `GetSize() = 3`。
3. `index >= GetSize()` 成立，取 `next_page_id`，`Fetch` 下一页并归还当前页，`index` 置 0。
4. 当前页为 `[4,5,6]`，再次二分，`KeyAt(1) = 5` 不小于 5，`index` 收敛到 1。
5. 返回迭代器，`*it` 得到键 5 对应的 `RID(0, 5)`。

### 示例三：键落在页间缝隙

插入偶数 2, 4, 6, 8, 10, 12 之后，叶链形如：

```
leaf [2,4,6] -> [8,10,12]
       next       next = INVALID
```

查询 `Begin(7)`：

1. 内部页二分，7 位于两个子树键之间，仍走最左孩子。
2. 叶子页 `[2,4,6]` 上二分，所有键都小于 7，`index` 停在 3。
3. `3 >= 3` 成立，进入下一页并把 `index` 置 0。
4. `*it` 得到 8。

这条路径与"键大于本页最大键"共用同一个越界分支，区别只在于下一页的最小键是否仍然大于查询键。`while` 而非 `if`，是因为下一页也可能为空页。

## 测试与实际结果

### 环境

| 项目 | 取值 |
| --- | --- |
| 系统 | WSL Ubuntu 22.04 |
| 编译器 | clang++-14 |
| 构建类型 | Debug，未启用 sanitizer（`build/` 为既有目录） |
| 测试目标 | `p2_quality_iterator_test` |
| 测试文件 | `test/p2_quality/p2_quality_iterator_test.cpp` |

### 命令与结果

| 步骤 | 命令 | 结果 |
| --- | --- | --- |
| 配置 | `cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug` | 完成，Configuring 1.1 s、Generating 1.4 s |
| 编译 | `cmake --build build --target p2_quality_iterator_test -j 4` | 通过，`libbustub.a` 与测试目标均链接成功 |
| 全部用例 | `./build/test/p2_quality_iterator_test` | `[  PASSED  ] 10 tests.`，合计 42 ms |
| pin 归零验证 | 临时探针手工构造三页叶链（容量 3，分别装 1-3、4-6、7-8） | 整链扫描得 1 至 8；从第二页下标 1 起扫得 5 至 8；结束后三页 `DeletePage` 均返回 `true` |
| 重复运行 | `--gtest_repeat=20` | 未执行，留待汇总验收时统一安排 |
| ASan / TSan | 独立构建目录 | 由组长在集成阶段执行，结果见末节 |

十个用例及其覆盖点：

| 用例 | 覆盖点 | 当前状态 |
| --- | --- | --- |
| `EmptyTreeIsEnd` | 空树两个入口、结束态相等 | 通过 |
| `SingleLeafPageScan` | 单页内递增 | 通过 |
| `MultiPageScanCrossesLeafChain` | 跨页后结果完整、键严格递增 | 通过 |
| `IncrementPastLastElementStaysEnd` | 越界后停在结束态、幂等 | 通过 |
| `BeginWithExistingKey` | 十个键逐个定位到自身 | 通过 |
| `BeginWithMissingKeyReturnsSuccessor` | 缺失键定位到后继，覆盖页间缝隙 | 通过 |
| `BeginBelowMinimumEqualsBegin` | 小于最小值时等价于 `Begin()` | 通过 |
| `BeginBeyondMaximumIsEnd` | 大于最大值时返回结束态 | 通过 |
| `ScanFromKeyMatchesSuffix` | 十个起点各扫一遍，结果等于整表后缀 | 通过 |
| `DeleteKeepsLeafChainIntact` | 删除后叶链不断裂 | 通过 |

`DeletePage` 作为 pin 检查手段的理由：缓冲区管理器在页面仍被 pin 时拒绝删除该页，因此三次删除全部成功即可反证扫描结束后没有任何页处于 pin 状态，同时覆盖"析构未归还"与"重复归还导致计数为负"两种错误。

## 问题与修复

### 1 探针期望值写错

- 输入：三页叶链 `[1,2,3]`、`[4,5,6]`、`[7,8]`，从第二页下标 1 开始扫描。
- 现象：测试报期望 `{6,7,8}` 与实际 `{5,6,7,8}` 不符。
- 根因：下标 1 是第二页的第二个元素，即键 5，扫描本应从 5 开始。期望值写错，实现无误。
- 修复：改期望为 `{5,6,7,8}`，不改实现。
- 回归：探针重跑通过，且三页 `DeletePage` 均成功。

### 2 换行符导致整文件重写

- 输入：用编辑器写回 `src/storage/index/b_plus_tree.cpp`。
- 现象：`git diff --stat` 显示 739 行改动，等同整文件重写。
- 根因：仓库工作区文件为 CRLF，`.gitattributes` 仅声明 `*.slt` 使用 LF，`core.autocrlf=false`，写回时按 LF 覆盖即产生全文件差异。
- 修复：写回后统一转回 CRLF（`sed -i 's/\r$//'` 再 `sed -i 's/$/\r/'`）。
- 回归：`git diff --stat` 恢复为真实改动量，三个文件分别为 21、106、99 行。

### 3 新增测试文件未重新生成构建规则

- 输入：新增 `test/p2_quality/p2_quality_iterator_test.cpp` 后直接构建该目标。
- 现象：`gmake: *** No rule to make target 'p2_quality_iterator_test'`。
- 根因：`test/CMakeLists.txt` 使用 `file(GLOB_RECURSE ... CONFIGURE_DEPENDS ...)` 收集用例，新增文件需要重新执行 configure 才能进入构建表。
- 修复：`cmake -S . -B build` 重新生成。
- 回归：目标可构建，用例可执行。

### 4 相等比较与非 const 成员冲突

- 输入：按直觉在 `operator==` 内调用 `IsEnd()`。
- 现象：编译失败，`IsEnd()` 为非 const 成员函数，无法在 const 的 `operator==` 中调用。
- 根因：骨架把 `IsEnd()` 声明为非 const，而比较运算符按惯例应为 const。
- 修复：不调用 `IsEnd()`，直接比较 `page_` 与 `index_`，语义与之一致。
- 回归：编译通过，两个结束迭代器相等的行为由 `EmptyTreeIsEnd` 覆盖。

## 本人贡献与答辩

### 关键决定

| 决定 | 理由 |
| --- | --- |
| 结束态用 `page_ == nullptr` 表示 | 单一来源、不持 pin、结束迭代器彼此相等 |
| 禁止复制、允许移动 | 一个 pin 只能有一个所有者，复制会导致重复归还且无断言触发 |
| `operator++` 跨页先取后放 | 保证任何时刻至少一页被 pin，避免读到已回收的页 |
| `Begin()` 内联下行而不调用 `FindLeafPage` | 避免与成员二形成硬依赖，使分支可任意顺序合并 |
| 迭代器内部不加锁 | 锁的层次在 `FetchPage` / `Unpin` 外层，由成员五统一处理，避免嵌套与跨页双锁 |
| `operator!=` 实现为取反 | 保证两个运算符判定永远互补 |

### 相关源码位置

- `src/include/storage/index/index_iterator.h:24`：类定义、三个成员、删除复制与移动声明。
- `src/storage/index/index_iterator.cpp:34`：析构归还 pin。
- `src/storage/index/index_iterator.cpp:76`：跨页递增，含空页跳过与收缩为结束态。
- `src/storage/index/b_plus_tree.cpp:75`：`Begin()` 空树判定与最左下行。
- `src/storage/index/b_plus_tree.cpp:119`：`Begin(key)` 两级二分与缝隙处理。
- `test/p2_quality/p2_quality_iterator_test.cpp:108` 起：十个用例。

### 可能的提问与回答

问：为什么 `Begin()` 用 `root_page_id_` 判空树，而不是 `IsEmpty()`。
答：基线的 `IsEmpty()` 恒返回 `true`，`GetRootPageId()` 恒返回 0（页号 0 是头部页），两者都是占位实现。构造函数已把 `root_page_id_` 初始化为 `INVALID_PAGE_ID`，它是根页号的唯一真值来源。

问：迭代器为什么禁止复制。
答：复制使两个对象持有同一个 pin，析构时各归还一次，该页被提前允许换出，后续访问读到已被复用的内容，且不会触发任何断言。禁止复制是在类型层面消除这类错误。

问：`Begin(key)` 里为什么既要处理"键大于本页最大键"，又要处理"键落在两页之间"。
答：两者在叶子页二分后都表现为 `index == GetSize()`，处理方式相同，因此共用一个越界分支。区别只在于进入下一页后，下一页的最小键是否仍大于查询键。

### 汇总职责的当前进度

本人同时负责 `reports/p2/report.md` 与 `reports/p2/acceptance.md` 的汇总。五个模块已于 2026-12-08 全部合入 `project2`（顶端 `f7ca6fdd`），迭代器模块的实测数据已在验收分支上取得，可以开始填写汇总表；其余模块的结果按其各自报告引用，不在本文件重述。


## 2026-12-08 组长审阅与集成（何佳绮）

本 PR 已从接口草案扩展为迭代器实现。组长同步最新查询／插入基线后发现，测试夹具没有预留 header 页，首次 Insert 会把第 0 页同时用作根和 header，SingleLeafPageScan 实际卡住。补充 header 分配与 Unpin 后，9 项不依赖删除的迭代器用例全部通过。

Begin/Begin(key) 统一调用公共 FindLeafPage 与 LeafPage::KeyIndex，删除重复的树遍历；Fetch 资源失败明确抛出异常，不再假装扫描正常结束。保留成员四的结束态、移动语义、页 pin 归属及原始提交署名。

本次 ASan 结果：迭代器 9/9、插入 4/4、分裂回归 2/2 通过。DeleteKeepsLeafChainIntact 依赖尚未提交的成员三 Remove，原断言保留，暂不列入本阶段通过数。页面及 P1 回归由公共 CI 一并执行。后续并发扫描锁由成员五在 #8 接入。

## 2026-12-09 集成后验收（吴雅卓）

在 `project2` 顶端 `f7ca6fdd` 上重新配置并构建，执行全部十个迭代器用例。

| 项目 | 取值 |
| --- | --- |
| 分支 / 提交 | `p2/04-acceptance`，基于 `project2` 的 `f7ca6fdd` |
| 配置命令 | `cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug` |
| 构建命令 | `cmake --build build --target p2_quality_iterator_test -j 4` |
| 执行命令 | `./build/test/p2_quality_iterator_test` |
| 结果 | 10 个用例全部通过，合计 42 ms |

各用例耗时：`EmptyTreeIsEnd` 5 ms、`SingleLeafPageScan` 4 ms、`MultiPageScanCrossesLeafChain` 5 ms、`IncrementPastLastElementStaysEnd` 4 ms、`BeginWithExistingKey` 3 ms、`BeginWithMissingKeyReturnsSuccessor` 4 ms、`BeginBelowMinimumEqualsBegin` 3 ms、`BeginBeyondMaximumIsEnd` 2 ms、`ScanFromKeyMatchesSuffix` 3 ms、`DeleteKeepsLeafChainIntact` 4 ms。

与前一次执行相比有三处不同。其一，不再需要临时应用 PR #7 的 `GetItem` 补丁，该接口已随主线合入。其二，`DeleteKeepsLeafChainIntact` 依赖的 `Remove` 由成员三实现并合入，该用例由未执行转为通过，原先仅用于验证 pin 归零的手工探针不再需要。其三，`Insert` 由插入模块实现，测试夹具中的插入调用产生真实树结构，前次因插入恒返回 `false` 而无法运行的其他用例全部生效。

结论的适用范围：本节只覆盖迭代器模块的十个用例。P1 回归、页面模块与插入删除的完整回归由各自报告及公共 CI 记录，不在本节重复。
