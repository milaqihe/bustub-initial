# 任务 4 · 迭代器、独立边界测试与验收

负责人：吴雅卓（`WUCROW2006`）；实现见 [PR #6](https://github.com/milaqihe/bustub-initial/pull/6)，最终记录与原始截图见 [PR #11](https://github.com/milaqihe/bustub-initial/pull/11)。组长在集成中统一公共查找与读锁生命周期，并补齐全组总报告和额外证据。

## 迭代器状态与资源

结束态由 `page_ == nullptr` 表示，End() 返回默认构造对象，不获取页面。迭代器保存 BufferPoolManager 指针、当前叶页、槽位和 read_latched 状态。禁止复制，允许移动：一个 pin 与对应读锁只有一个所有者。

Begin() 沿最左孩子定位叶子；Begin(key) 在定位叶子中用 KeyIndex 找到第一个不小于 key 的位置。超过本页最大键时通过递增进入后继，超过全树最大值时为 End。

解引用返回叶子 GetItem 的 const 引用，该引用只在当前页仍由迭代器持有时有效。跨页先 Fetch 下一页并尝试读锁，成功后才释放旧页的锁与 pin。冲突明确抛出 ScanConflictException，释放资源后由调用者重新开始扫描。移动赋值先释放旧资源，析构及到达 End 均先 RUnlatch 再 Unpin。

## 十项边界用例

| 用例 | 验证 |
| --- | --- |
| EmptyTreeIsEnd | 空树、指定起点、结束态比较 |
| SingleLeafPageScan | 单叶页顺序扫描 |
| MultiPageScanCrossesLeafChain | 跨页完整性与严格有序 |
| IncrementPastLastElementStaysEnd | 越过末尾保持结束态 |
| BeginWithExistingKey | 命中现有起点 |
| BeginWithMissingKeyReturnsSuccessor | 缺失键与页间缝隙取后继 |
| BeginBelowMinimumEqualsBegin | 小于最小键 |
| BeginBeyondMaximumIsEnd | 大于最大键 |
| ScanFromKeyMatchesSuffix | 指定起点扫描等于全表后缀 |
| DeleteKeepsLeafChainIntact | 删除、合并后叶链与扫描 |

当前集成代码 **10/10** 全部通过。`test/p2_quality/p2_quality_iterator_test.cpp` 中断言和预期保留；#11 仅精简注释并归档记录。

## 本人独立验收证据

吴雅卓在 WSL Ubuntu 22.04、Debug、Clang 14、CMake 3.31 环境下重新配置、构建并运行全部十项。2026-12-09 记录为 42 ms，2026-12-11 截图对应另一次实际运行，为 37 ms，二者均为 10/10。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --target p2_quality_iterator_test -j 4
./build/test/p2_quality_iterator_test
```

![吴雅卓原始构建与测试截图](../assets/01-build-test.png)

## 集成中的修复

初版测试夹具没有预留第 0 页，首次插入可能让根与 Header Page 复用同一页。组长补充分配 header 和 Unpin 后，原先卡住的测试通过。Begin 两个入口后来统一调用公共带读锁查找，移除重复下行代码；删除接入后第十项原断言通过。

最终全组 P2、P1、ASan、TSan、并发与压力验收见 [总验收记录](../acceptance.md)。源码入口为 `src/include/storage/index/index_iterator.h`、`src/storage/index/index_iterator.cpp` 和树的 Begin/End。
