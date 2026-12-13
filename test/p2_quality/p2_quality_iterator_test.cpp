//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// p2_quality_iterator_test.cpp
//
// Identification: test/p2_quality/p2_quality_iterator_test.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "buffer/buffer_pool_manager_instance.h"
#include "gtest/gtest.h"
#include "storage/index/b_plus_tree.h"
#include "test_util.h"  // NOLINT

namespace bustub {

namespace {

using P2Key = GenericKey<8>;
using P2Value = RID;
using P2Comparator = GenericComparator<8>;
using P2Tree = BPlusTree<P2Key, P2Value, P2Comparator>;

constexpr int kPoolSize = 50;
constexpr int kLeafMaxSize = 3;
constexpr int kInternalMaxSize = 4;
constexpr const char *kDbFile = "p2_quality_iterator_test.db";
constexpr const char *kLogFile = "p2_quality_iterator_test.log";

}  // namespace

// 迭代器边界回归测试
class P2QualityIteratorTest : public ::testing::Test {
 protected:
  void SetUp() override {
    key_schema_ = ParseCreateStatement("a bigint");
    comparator_ = std::make_unique<P2Comparator>(key_schema_.get());
    disk_manager_ = new DiskManager(kDbFile);
    bpm_ = new BufferPoolManagerInstance(kPoolSize, disk_manager_);
    page_id_t header_page_id;
    ASSERT_NE(bpm_->NewPage(&header_page_id), nullptr);
    ASSERT_EQ(header_page_id, HEADER_PAGE_ID);
    bpm_->UnpinPage(header_page_id, true);
    tree_ = new P2Tree("p2_quality_iterator", bpm_, *comparator_, kLeafMaxSize, kInternalMaxSize);
  }

  void TearDown() override {
    delete tree_;
    delete bpm_;
    delete disk_manager_;
    remove(kDbFile);
    remove(kLogFile);
  }

  void InsertKey(int64_t key) {
    P2Value rid(0, static_cast<uint32_t>(key));
    EXPECT_TRUE(tree_->Insert(KeyOf(key), rid));
  }

  static auto KeyOf(int64_t key) -> P2Key {
    P2Key index_key;
    index_key.SetFromInteger(key);
    return index_key;
  }

  auto SlotsOfScan() -> std::vector<int64_t> {
    std::vector<int64_t> slots;
    for (auto iter = tree_->Begin(); iter != tree_->End(); ++iter) {
      slots.push_back(static_cast<int64_t>((*iter).second.GetSlotNum()));
    }
    return slots;
  }

  auto SlotsOfScanFrom(const P2Key &start) -> std::vector<int64_t> {
    std::vector<int64_t> slots;
    for (auto iter = tree_->Begin(start); iter != tree_->End(); ++iter) {
      slots.push_back(static_cast<int64_t>((*iter).second.GetSlotNum()));
    }
    return slots;
  }

  auto KeysOfScan() -> std::vector<P2Key> {
    std::vector<P2Key> keys;
    for (auto iter = tree_->Begin(); iter != tree_->End(); ++iter) {
      keys.push_back((*iter).first);
    }
    return keys;
  }

  std::unique_ptr<Schema> key_schema_;
  std::unique_ptr<P2Comparator> comparator_;
  DiskManager *disk_manager_{nullptr};
  BufferPoolManagerInstance *bpm_{nullptr};
  P2Tree *tree_{nullptr};
};

TEST_F(P2QualityIteratorTest, EmptyTreeIsEnd) {
  auto iter = tree_->Begin();
  EXPECT_TRUE(iter.IsEnd());
  EXPECT_TRUE(iter == tree_->End());

  auto seek_iter = tree_->Begin(KeyOf(1));
  EXPECT_TRUE(seek_iter.IsEnd());
  EXPECT_TRUE(seek_iter == tree_->End());
}

TEST_F(P2QualityIteratorTest, SingleLeafPageScan) {
  InsertKey(1);
  InsertKey(2);
  InsertKey(3);

  const std::vector<int64_t> expected{1, 2, 3};
  EXPECT_EQ(SlotsOfScan(), expected);
}

TEST_F(P2QualityIteratorTest, MultiPageScanCrossesLeafChain) {
  std::vector<int64_t> expected;
  for (int64_t key = 1; key <= 10; key++) {
    InsertKey(key);
    expected.push_back(key);
  }

  EXPECT_EQ(SlotsOfScan(), expected);

  auto keys = KeysOfScan();
  ASSERT_EQ(keys.size(), expected.size());
  for (size_t i = 1; i < keys.size(); i++) {
    EXPECT_LT((*comparator_)(keys[i - 1], keys[i]), 0) << "扫描结果在第 " << i << " 个位置不严格递增";
  }
}

TEST_F(P2QualityIteratorTest, IncrementPastLastElementStaysEnd) {
  for (int64_t key = 1; key <= 10; key++) {
    InsertKey(key);
  }

  auto iter = tree_->Begin();
  int64_t visited = 0;
  while (!iter.IsEnd()) {
    visited++;
    ++iter;
  }
  EXPECT_EQ(visited, 10);
  EXPECT_TRUE(iter == tree_->End());

  ++iter;
  EXPECT_TRUE(iter.IsEnd());
  EXPECT_TRUE(iter == tree_->End());
}

TEST_F(P2QualityIteratorTest, BeginWithExistingKey) {
  for (int64_t key = 1; key <= 10; key++) {
    InsertKey(key);
  }

  for (int64_t key = 1; key <= 10; key++) {
    auto iter = tree_->Begin(KeyOf(key));
    ASSERT_FALSE(iter.IsEnd()) << "键 " << key << " 存在，Begin 不应返回结束态";
    EXPECT_EQ(static_cast<int64_t>((*iter).second.GetSlotNum()), key);
  }
}

TEST_F(P2QualityIteratorTest, BeginWithMissingKeyReturnsSuccessor) {
  for (int64_t key = 2; key <= 20; key += 2) {
    InsertKey(key);
  }

  for (int64_t key = 3; key <= 19; key += 2) {
    auto iter = tree_->Begin(KeyOf(key));
    ASSERT_FALSE(iter.IsEnd()) << "键 " << key << " 缺失，应返回其后继";
    EXPECT_EQ(static_cast<int64_t>((*iter).second.GetSlotNum()), key + 1);
  }
}

TEST_F(P2QualityIteratorTest, BeginBelowMinimumEqualsBegin) {
  for (int64_t key = 5; key <= 15; key++) {
    InsertKey(key);
  }

  auto from_key = tree_->Begin(KeyOf(-100));
  auto from_begin = tree_->Begin();
  EXPECT_FALSE(from_key.IsEnd());
  EXPECT_FALSE(from_begin.IsEnd());
  EXPECT_TRUE(from_key == from_begin);
  EXPECT_EQ(static_cast<int64_t>((*from_key).second.GetSlotNum()), 5);
}

TEST_F(P2QualityIteratorTest, BeginBeyondMaximumIsEnd) {
  for (int64_t key = 1; key <= 10; key++) {
    InsertKey(key);
  }

  auto iter = tree_->Begin(KeyOf(1000));
  EXPECT_TRUE(iter.IsEnd());
  EXPECT_TRUE(iter == tree_->End());
}

TEST_F(P2QualityIteratorTest, ScanFromKeyMatchesSuffix) {
  std::vector<int64_t> all;
  for (int64_t key = 1; key <= 10; key++) {
    InsertKey(key);
    all.push_back(key);
  }

  for (int64_t key = 1; key <= 10; key++) {
    const std::vector<int64_t> expected(all.begin() + (key - 1), all.end());
    EXPECT_EQ(SlotsOfScanFrom(KeyOf(key)), expected) << "从键 " << key << " 起扫描的后缀不一致";
  }
}

TEST_F(P2QualityIteratorTest, DeleteKeepsLeafChainIntact) {
  for (int64_t key = 1; key <= 10; key++) {
    InsertKey(key);
  }

  for (int64_t key = 1; key <= 10; key += 2) {
    tree_->Remove(KeyOf(key));
  }

  std::vector<int64_t> expected;
  for (int64_t key = 2; key <= 10; key += 2) {
    expected.push_back(key);
  }
  EXPECT_EQ(SlotsOfScan(), expected);
}

}  // namespace bustub
