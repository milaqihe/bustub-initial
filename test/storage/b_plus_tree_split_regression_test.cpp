#include <algorithm>
#include <numeric>
#include <queue>
#include <random>
#include <set>
#include <utility>
#include <vector>

#include "buffer/buffer_pool_manager_instance.h"
#include "gtest/gtest.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"
#include "storage/page/header_page.h"
#include "test_util.h"  // NOLINT

namespace bustub {
namespace {
using Key = GenericKey<8>;
using Comparator = GenericComparator<8>;
using Internal = BPlusTreeInternalPage<Key, page_id_t, Comparator>;
using Leaf = BPlusTreeLeafPage<Key, RID, Comparator>;

auto KeyOf(int64_t value) -> Key {
  Key key;
  key.SetFromInteger(value);
  return key;
}

void CheckInsertion(int pool_size, int leaf_size, int internal_size, int order, int count) {
  SCOPED_TRACE(::testing::Message() << "pool=" << pool_size << " leaf=" << leaf_size << " internal=" << internal_size
                                    << " order=" << order);
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(pool_size, &disk);
  auto schema = ParseCreateStatement("a bigint");
  Comparator comparator(schema.get());
  BPlusTree<Key, RID, Comparator> tree("split", &bpm, comparator, leaf_size, internal_size);
  page_id_t header;
  ASSERT_NE(bpm.NewPage(&header), nullptr);
  ASSERT_EQ(header, HEADER_PAGE_ID);
  std::vector<int> keys(count);
  std::iota(keys.begin(), keys.end(), 1);
  if (order == 1) {
    std::reverse(keys.begin(), keys.end());
  } else if (order == 2) {
    std::shuffle(keys.begin(), keys.end(), std::mt19937(47));
  }
  std::vector<int> accepted;
  for (int key : keys) {
    ASSERT_TRUE(tree.Insert(KeyOf(key), RID(key)));
    accepted.push_back(key);
    for (int existing : accepted) {
      std::vector<RID> result;
      ASSERT_TRUE(tree.GetValue(KeyOf(existing), &result)) << "inserted=" << key << " missing=" << existing;
      ASSERT_EQ(result.size(), 1);
      EXPECT_EQ(result[0], RID(existing));
    }
  }
  EXPECT_FALSE(tree.Insert(KeyOf(1), RID(999)));
  std::vector<RID> original;
  ASSERT_TRUE(tree.GetValue(KeyOf(1), &original));
  ASSERT_EQ(original.size(), 1);
  EXPECT_EQ(original[0], RID(1));
  std::vector<RID> absent;
  EXPECT_FALSE(tree.GetValue(KeyOf(count + 1), &absent));
  EXPECT_TRUE(absent.empty());

  std::queue<std::pair<page_id_t, page_id_t>> pending;
  pending.emplace(tree.GetRootPageId(), INVALID_PAGE_ID);
  std::set<page_id_t> seen;
  std::vector<page_id_t> leaves;
  std::vector<int64_t> actual_keys;
  while (!pending.empty()) {
    auto [id, parent] = pending.front();
    pending.pop();
    ASSERT_TRUE(seen.insert(id).second);
    Page *page = bpm.FetchPage(id);
    ASSERT_NE(page, nullptr);
    auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
    EXPECT_EQ(node->GetParentPageId(), parent) << "child=" << id;
    EXPECT_GE(node->GetSize(), node->GetMinSize());
    EXPECT_LE(node->GetSize(), node->GetMaxSize());
    if (node->IsLeafPage()) {
      leaves.push_back(id);
      auto *leaf = reinterpret_cast<Leaf *>(node);
      for (int i = 0; i < leaf->GetSize(); i++) {
        actual_keys.push_back(leaf->KeyAt(i).ToString());
      }
    } else {
      auto *internal = reinterpret_cast<Internal *>(node);
      for (int i = 0; i < internal->GetSize(); i++) {
        pending.emplace(internal->ValueAt(i), id);
      }
    }
    ASSERT_TRUE(bpm.UnpinPage(id, false));
  }
  ASSERT_EQ(actual_keys.size(), static_cast<size_t>(count));
  for (int i = 0; i < count; i++) {
    EXPECT_EQ(actual_keys[i], i + 1);
  }
  for (size_t i = 0; i < leaves.size(); i++) {
    auto *page = bpm.FetchPage(leaves[i]);
    ASSERT_NE(page, nullptr);
    auto *leaf = reinterpret_cast<Leaf *>(page->GetData());
    EXPECT_EQ(leaf->GetNextPageId(), i + 1 < leaves.size() ? leaves[i + 1] : INVALID_PAGE_ID);
    bpm.UnpinPage(leaves[i], false);
  }
  auto *page = bpm.FetchPage(HEADER_PAGE_ID);
  page_id_t recorded;
  ASSERT_TRUE(reinterpret_cast<HeaderPage *>(page)->GetRootId("split", &recorded));
  EXPECT_EQ(recorded, tree.GetRootPageId());
  bpm.UnpinPage(HEADER_PAGE_ID, false);
  bpm.UnpinPage(header, true);
  for (size_t i = 0; i < bpm.GetPoolSize(); i++) {
    EXPECT_EQ(bpm.GetPages()[i].GetPinCount(), 0);
  }
}
}  // namespace

// Concurrent crabbing retains unsafe ancestors and reserves the split chain.
// Three-frame exhaustion is covered separately, including preservation of accepted keys.
TEST(BPlusTreeSplitRegressionTest, RetainedWritePathPreservesMovedParents) { CheckInsertion(64, 3, 3, 0, 30); }

TEST(BPlusTreeSplitRegressionTest, TwoChildInternalCapacityPreservesRouting) { CheckInsertion(64, 3, 2, 0, 10); }

TEST(BPlusTreeSplitRegressionTest, CapacityAndInsertionOrderMatrix) {
  for (int leaf = 2; leaf <= 7; leaf++) {
    for (int internal = 3; internal <= 7; internal++) {
      for (int order = 0; order < 3; order++) {
        CheckInsertion(64, leaf, internal, order, 60);
        if (::testing::Test::HasFatalFailure()) {
          return;
        }
      }
    }
  }
}
}  // namespace bustub
