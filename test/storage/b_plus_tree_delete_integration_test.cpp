#include <algorithm>
#include <atomic>
#include <numeric>
#include <queue>
#include <random>
#include <set>
#include <thread>  // NOLINT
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
using Tree = BPlusTree<Key, RID, Comparator>;
using Leaf = BPlusTreeLeafPage<Key, RID, Comparator>;
using Internal = BPlusTreeInternalPage<Key, page_id_t, Comparator>;
auto KeyOf(int64_t value) -> Key {
  Key key;
  key.SetFromInteger(value);
  return key;
}

class DeleteHarness {
 public:
  DeleteHarness(int leaf = 4, int internal = 4, int frames = 256)
      : bpm_(frames, &disk_), comparator_(schema_.get()), tree_("delete", &bpm_, comparator_, leaf, internal) {
    page_id_t header;
    BUSTUB_ASSERT(bpm_.NewPage(&header) != nullptr && header == HEADER_PAGE_ID, "reserve test header");
    bpm_.UnpinPage(header, true);
  }

  void Insert(int64_t key) {
    const bool expected = expected_.insert(key).second;
    EXPECT_EQ(tree_.Insert(KeyOf(key), RID(key)), expected);
    registered_ = true;
  }
  void Remove(int64_t key) {
    tree_.Remove(KeyOf(key));
    expected_.erase(key);
  }
  auto Scan() -> std::vector<int64_t> {
    std::vector<int64_t> values;
    for (auto it = tree_.Begin(); it != tree_.End(); ++it) {
      values.push_back((*it).first.ToString());
    }
    return values;
  }
  void Check() {
    const page_id_t root = tree_.GetRootPageId();
    EXPECT_EQ(tree_.IsEmpty(), expected_.empty());
    EXPECT_EQ(root == INVALID_PAGE_ID, expected_.empty());
    std::vector<int64_t> expected(expected_.begin(), expected_.end());
    EXPECT_EQ(Scan(), expected);
    for (int64_t key : expected_) {
      std::vector<RID> values;
      ASSERT_TRUE(tree_.GetValue(KeyOf(key), &values));
      ASSERT_EQ(values.size(), 1);
      EXPECT_EQ(values[0], RID(key));
    }
    struct Node {
      page_id_t id_;
      page_id_t parent_;
      int depth_;
      bool has_low_;
      bool has_high_;
      Key low_;
      Key high_;
    };
    std::queue<Node> pending;
    if (root != INVALID_PAGE_ID) {
      pending.push({root, INVALID_PAGE_ID, 0, false, false, Key{}, Key{}});
    }
    std::set<page_id_t> seen;
    std::vector<page_id_t> leaves;
    std::vector<int64_t> routed_keys;
    int leaf_depth = -1;
    while (!pending.empty()) {
      Node work = pending.front();
      pending.pop();
      ASSERT_TRUE(seen.insert(work.id_).second);
      Page *page = bpm_.FetchPage(work.id_);
      ASSERT_NE(page, nullptr);
      auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
      EXPECT_EQ(node->GetPageId(), work.id_);
      EXPECT_EQ(node->GetParentPageId(), work.parent_);
      EXPECT_GE(node->GetSize(), node->GetMinSize());
      EXPECT_LE(node->GetSize(), node->GetMaxSize());
      if (node->IsLeafPage()) {
        auto *leaf = reinterpret_cast<Leaf *>(node);
        if (leaf_depth == -1) {
          leaf_depth = work.depth_;
        }
        EXPECT_EQ(work.depth_, leaf_depth);
        leaves.push_back(work.id_);
        for (int i = 0; i < leaf->GetSize(); i++) {
          Key key = leaf->KeyAt(i);
          if (work.has_low_) {
            EXPECT_GE(comparator_(key, work.low_), 0);
          }
          if (work.has_high_) {
            EXPECT_LT(comparator_(key, work.high_), 0);
          }
          routed_keys.push_back(key.ToString());
        }
      } else {
        auto *internal = reinterpret_cast<Internal *>(node);
        for (int i = 0; i < internal->GetSize(); i++) {
          pending.push({internal->ValueAt(i), work.id_, work.depth_ + 1, i > 0 || work.has_low_,
                        i + 1 < internal->GetSize() || work.has_high_, i > 0 ? internal->KeyAt(i) : work.low_,
                        i + 1 < internal->GetSize() ? internal->KeyAt(i + 1) : work.high_});
        }
      }
      bpm_.UnpinPage(work.id_, false);
    }
    EXPECT_EQ(routed_keys, expected);
    for (size_t i = 0; i < leaves.size(); i++) {
      auto *page = bpm_.FetchPage(leaves[i]);
      ASSERT_NE(page, nullptr);
      EXPECT_EQ(reinterpret_cast<Leaf *>(page->GetData())->GetNextPageId(),
                i + 1 < leaves.size() ? leaves[i + 1] : INVALID_PAGE_ID);
      bpm_.UnpinPage(leaves[i], false);
    }
    Page *header_page = bpm_.FetchPage(HEADER_PAGE_ID);
    ASSERT_NE(header_page, nullptr);
    auto *header = reinterpret_cast<HeaderPage *>(header_page);
    page_id_t recorded;
    EXPECT_EQ(header->GetRootId("delete", &recorded), registered_);
    if (registered_) {
      EXPECT_EQ(recorded, root);
    }
    EXPECT_EQ(header->GetRecordCount(), registered_ ? 1 : 0);
    bpm_.UnpinPage(HEADER_PAGE_ID, false);
    for (size_t i = 0; i < bpm_.GetPoolSize(); i++) {
      EXPECT_EQ(bpm_.GetPages()[i].GetPinCount(), 0);
    }
    EXPECT_FALSE(Page::HasThreadReadLatch());
  }

  DiskManagerUnlimitedMemory disk_;
  BufferPoolManagerInstance bpm_;
  std::unique_ptr<Schema> schema_{ParseCreateStatement("a bigint")};
  Comparator comparator_;
  Tree tree_;
  std::set<int64_t> expected_;
  bool registered_{false};
};
}  // namespace

TEST(BPlusTreeDeleteIntegrationTest, BorrowMergeAndRootShrinkMatrix) {
  for (auto [leaf, internal] : std::vector<std::pair<int, int>>{{2, 3}, {3, 3}, {3, 4}, {4, 3}, {4, 4}, {5, 5}}) {
    for (int order = 0; order < 4; order++) {
      SCOPED_TRACE(::testing::Message() << leaf << '/' << internal << " order=" << order);
      DeleteHarness harness(leaf, internal);
      std::vector<int64_t> keys(32);
      std::iota(keys.begin(), keys.end(), 1);
      std::shuffle(keys.begin(), keys.end(), std::mt19937(71));
      for (int64_t key : keys) {
        harness.Insert(key);
      }
      std::sort(keys.begin(), keys.end());
      if (order == 1) {
        std::reverse(keys.begin(), keys.end());
      } else if (order == 2) {
        std::shuffle(keys.begin(), keys.end(), std::mt19937(23));
      } else if (order == 3) {
        std::vector<int64_t> alternating;
        for (int i = 0; i < 16; i++) {
          alternating.push_back(keys[i]);
          alternating.push_back(keys[31 - i]);
        }
        keys = alternating;
      }
      for (int64_t key : keys) {
        harness.Remove(key);
        harness.Check();
        if (::testing::Test::HasFatalFailure()) {
          return;
        }
        std::vector<RID> absent;
        EXPECT_FALSE(harness.tree_.GetValue(KeyOf(key), &absent));
      }
    }
  }
}

TEST(BPlusTreeDeleteIntegrationTest, UnaryInternalBoundary) {
  for (int leaf : {2, 3}) {
    DeleteHarness harness(leaf, 2);
    for (int64_t key = 1; key <= 12; key++) {
      harness.Insert(key);
    }
    for (int64_t key : {6, 1, 12, 5, 2, 11, 4, 3, 10, 7, 9, 8}) {
      harness.Remove(key);
      harness.Check();
    }
  }
}

TEST(BPlusTreeDeleteIntegrationTest, EmptyReinsertAndMissingKeysKeepOneHeaderRecord) {
  DeleteHarness harness(3, 3);
  harness.Check();
  for (int round = 0; round < 3; round++) {
    for (int64_t key = 1; key <= 48; key++) {
      harness.Insert(key);
    }
    for (int64_t key = 0; key < 48; key++) {
      harness.Remove(1000 + key);
    }
    harness.Check();
    for (int64_t key = 48; key >= 1; key--) {
      harness.Remove(key);
    }
    harness.Check();
  }
}

TEST(BPlusTreeDeleteIntegrationTest, RandomMixedOperationsMatchIndependentSet) {
  DeleteHarness harness(3, 4);
  std::mt19937 random(20261208);
  for (int i = 0; i < 1000; i++) {
    const int64_t key = 1 + random() % 100;
    if (random() % 2 == 0) {
      harness.Insert(key);
    } else {
      harness.Remove(key);
    }
    if (i % 10 == 0) {
      harness.Check();
    }
  }
  harness.Check();
}

TEST(BPlusTreeDeleteIntegrationTest, ParallelDeleteInsertAndStablePointReads) {
  DeleteHarness harness(7, 7);
  for (int64_t key = 1; key <= 600; key++) {
    harness.Insert(key);
  }
  std::atomic<bool> start{false};
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 6; worker++) {
    workers.emplace_back([&, worker] {
      Transaction transaction(worker);
      while (!start.load()) {
        std::this_thread::yield();
      }
      if (worker < 3) {
        for (int64_t key = 1 + worker * 100; key <= (worker + 1) * 100; key++) {
          harness.tree_.Remove(KeyOf(key), &transaction);
        }
      } else if (worker < 5) {
        for (int64_t key = 601 + (worker - 3) * 100; key <= 700 + (worker - 3) * 100; key++) {
          if (!harness.tree_.Insert(KeyOf(key), RID(key), &transaction)) {
            failures++;
          }
        }
      } else {
        for (int i = 0; i < 1000; i++) {
          const int64_t key = 401 + i % 200;
          std::vector<RID> values;
          if (!harness.tree_.GetValue(KeyOf(key), &values, &transaction) || values.size() != 1 ||
              !(values[0] == RID(key))) {
            failures++;
          }
        }
      }
      if (!transaction.GetPageSet()->empty() || !transaction.GetDeletedPageSet()->empty()) {
        failures++;
      }
    });
  }
  start = true;
  for (auto &worker : workers) {
    worker.join();
  }
  EXPECT_EQ(failures.load(), 0);
  harness.expected_.clear();
  for (int64_t key = 301; key <= 800; key++) {
    harness.expected_.insert(key);
  }
  harness.Check();
}

TEST(BPlusTreeDeleteIntegrationTest, RepeatedConcurrentDeletionIsIdempotent) {
  DeleteHarness harness(5, 5);
  for (int64_t key = 1; key <= 400; key++) {
    harness.Insert(key);
  }
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 4; worker++) {
    workers.emplace_back([&, worker] {
      Transaction transaction(worker);
      for (int64_t key = 1; key <= 300; key++) {
        harness.tree_.Remove(KeyOf(key), &transaction);
      }
    });
  }
  for (auto &worker : workers) {
    worker.join();
  }
  for (int64_t key = 1; key <= 300; key++) {
    harness.expected_.erase(key);
  }
  harness.Check();
}

TEST(BPlusTreeDeleteIntegrationTest, ScansDuringDeletionKeepStableKeys) {
  DeleteHarness harness(5, 5);
  for (int64_t key = 1; key <= 400; key++) {
    harness.Insert(key);
  }
  std::atomic<bool> done{false};
  std::thread writer([&] {
    Transaction transaction(1);
    for (int64_t key = 1; key < 400; key += 2) {
      harness.tree_.Remove(KeyOf(key), &transaction);
    }
    done = true;
  });
  int completed = 0;
  while (!done.load() || completed < 20) {
    try {
      auto values = harness.Scan();
      EXPECT_TRUE(std::is_sorted(values.begin(), values.end()));
      EXPECT_EQ(std::adjacent_find(values.begin(), values.end()), values.end());
      for (int64_t key = 2; key <= 400; key += 2) {
        EXPECT_TRUE(std::binary_search(values.begin(), values.end(), key));
      }
      completed++;
    } catch (const ScanConflictException &) {
      // The documented no-wait scan contract requires restarting the attempt.
    }
  }
  writer.join();
  for (int64_t key = 1; key < 400; key += 2) {
    harness.expected_.erase(key);
  }
  harness.Check();
}
}  // namespace bustub
