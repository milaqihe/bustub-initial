#include <algorithm>
#include <atomic>
#include <future>  // NOLINT
#include <numeric>
#include <thread>  // NOLINT
#include <utility>
#include <vector>

#include "buffer/buffer_pool_manager_instance.h"
#include "gtest/gtest.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"
#include "test_util.h"  // NOLINT

namespace bustub {
namespace {
using Key = GenericKey<8>;
using Comparator = GenericComparator<8>;
using Tree = BPlusTree<Key, RID, Comparator>;
using Leaf = BPlusTreeLeafPage<Key, RID, Comparator>;
auto KeyOf(int64_t value) -> Key {
  Key key;
  key.SetFromInteger(value);
  return key;
}
}  // namespace

class BPlusTreeConcurrentIntegrationTest : public ::testing::Test {
 protected:
  void SetUp() override {
    page_id_t id;
    ASSERT_NE(bpm_.NewPage(&id), nullptr);
    ASSERT_EQ(id, HEADER_PAGE_ID);
    bpm_.UnpinPage(id, true);
  }
  auto Scan() -> std::vector<int64_t> {
    std::vector<int64_t> values;
    for (auto it = tree_.Begin(); it != tree_.End(); ++it) {
      values.push_back((*it).first.ToString());
    }
    return values;
  }
  auto Unpinned() -> bool {
    for (size_t i = 0; i < bpm_.GetPoolSize(); i++) {
      if (bpm_.GetPages()[i].GetPinCount() != 0) {
        return false;
      }
    }
    return true;
  }
  DiskManagerUnlimitedMemory disk_;
  BufferPoolManagerInstance bpm_{256, &disk_};
  std::unique_ptr<Schema> schema_{ParseCreateStatement("a bigint")};
  Comparator comparator_{schema_.get()};
  Tree tree_{"concurrent", &bpm_, comparator_, 7, 7};
};

TEST_F(BPlusTreeConcurrentIntegrationTest, ParallelInsertAndPointReaders) {
  for (int64_t key = 10001; key <= 10020; key++) {
    ASSERT_TRUE(tree_.Insert(KeyOf(key), RID(key)));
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
      if (worker < 4) {
        for (int64_t key = worker + 1; key <= 800; key += 4) {
          if (!tree_.Insert(KeyOf(key), RID(key), &transaction)) {
            failures++;
          }
          if (!transaction.GetPageSet()->empty()) {
            failures++;
          }
        }
      } else {
        for (int i = 0; i < 1000; i++) {
          const int64_t key = 10001 + i % 20;
          std::vector<RID> result;
          if (!tree_.GetValue(KeyOf(key), &result, &transaction) || result.size() != 1 || !(result[0] == RID(key))) {
            failures++;
          }
        }
      }
    });
  }
  start = true;
  for (auto &worker : workers) {
    worker.join();
  }
  EXPECT_EQ(failures.load(), 0);
  std::vector<int64_t> expected(800);
  std::iota(expected.begin(), expected.end(), 1);
  for (int64_t key = 10001; key <= 10020; key++) {
    expected.push_back(key);
  }
  EXPECT_EQ(Scan(), expected);
  EXPECT_TRUE(Unpinned());
}

TEST_F(BPlusTreeConcurrentIntegrationTest, ConcurrentDuplicatesHaveExactlyOneWinner) {
  std::atomic<bool> start{false};
  std::atomic<int> inserted{0};
  std::vector<std::thread> writers;
  for (int i = 0; i < 6; i++) {
    writers.emplace_back([&, i] {
      Transaction transaction(i);
      while (!start.load()) {
        std::this_thread::yield();
      }
      for (int64_t key = 1; key <= 400; key++) {
        inserted += tree_.Insert(KeyOf(key), RID(key), &transaction) ? 1 : 0;
      }
    });
  }
  start = true;
  for (auto &writer : writers) {
    writer.join();
  }
  EXPECT_EQ(inserted.load(), 400);
  std::vector<int64_t> expected(400);
  std::iota(expected.begin(), expected.end(), 1);
  EXPECT_EQ(Scan(), expected);
  EXPECT_TRUE(Unpinned());
}

TEST_F(BPlusTreeConcurrentIntegrationTest, ScansStayOrderedWhileLeavesSplit) {
  for (int64_t key = 2; key <= 400; key += 2) {
    ASSERT_TRUE(tree_.Insert(KeyOf(key), RID(key)));
  }
  std::atomic<bool> done{false};
  std::thread writer([&] {
    Transaction transaction(1);
    for (int64_t key = 1; key < 400; key += 2) {
      tree_.Insert(KeyOf(key), RID(key), &transaction);
    }
    done = true;
  });
  int completed = 0;
  while (!done.load() || completed < 20) {
    try {
      auto values = Scan();
      EXPECT_TRUE(std::is_sorted(values.begin(), values.end()));
      EXPECT_EQ(std::adjacent_find(values.begin(), values.end()), values.end());
      for (int64_t key = 2; key <= 400; key += 2) {
        EXPECT_TRUE(std::binary_search(values.begin(), values.end(), key));
      }
      completed++;
    } catch (const ScanConflictException &) {
      // The declared no-wait scan contract permits restarting this scan.
    }
  }
  writer.join();
  std::vector<int64_t> expected(400);
  std::iota(expected.begin(), expected.end(), 1);
  EXPECT_EQ(Scan(), expected);
  EXPECT_TRUE(Unpinned());
}

TEST_F(BPlusTreeConcurrentIntegrationTest, MoveAssignmentReleasesOldReadLatch) {
  for (int64_t key = 1; key <= 20; key++) {
    ASSERT_TRUE(tree_.Insert(KeyOf(key), RID(key)));
  }
  Page *old = tree_.FindLeafPageRead(KeyOf(1));
  const page_id_t old_id = old->GetPageId();
  old->RUnlatch();
  bpm_.UnpinPage(old_id, false);
  {
    auto first = tree_.Begin();
    auto last = tree_.Begin(KeyOf(20));
    first = std::move(last);
    EXPECT_TRUE(last.IsEnd());
    EXPECT_EQ((*first).first.ToString(), 20);
    auto acquired = std::async(std::launch::async, [&] {
      Page *page = bpm_.FetchPage(old_id);
      const bool okay = page->TryWLatch();
      if (okay) {
        page->WUnlatch();
      }
      bpm_.UnpinPage(old_id, false);
      return okay;
    });
    EXPECT_TRUE(acquired.get());
  }
  EXPECT_TRUE(Unpinned());
}

TEST_F(BPlusTreeConcurrentIntegrationTest, HorizontalConflictThrowsAndReleasesBothPins) {
  for (int64_t key = 1; key <= 20; key++) {
    ASSERT_TRUE(tree_.Insert(KeyOf(key), RID(key)));
  }
  Page *first = tree_.FindLeafPageRead(KeyOf(1));
  auto *leaf = reinterpret_cast<Leaf *>(first->GetData());
  const page_id_t next = leaf->GetNextPageId();
  const int entries = leaf->GetSize();
  first->RUnlatch();
  bpm_.UnpinPage(first->GetPageId(), false);
  auto iterator = tree_.Begin();
  for (int i = 1; i < entries; i++) {
    ++iterator;
  }
  std::promise<void> held;
  std::promise<void> release;
  auto can_release = release.get_future();
  std::thread holder([&] {
    Page *page = bpm_.FetchPage(next);
    page->WLatch();
    held.set_value();
    can_release.wait();
    page->WUnlatch();
    bpm_.UnpinPage(next, false);
  });
  held.get_future().wait();
  EXPECT_THROW(++iterator, ScanConflictException);
  EXPECT_TRUE(iterator.IsEnd());
  release.set_value();
  holder.join();
  EXPECT_TRUE(Unpinned());
}

TEST(BPlusTreeConcurrentResourcesTest, ReservationFailurePreservesPreviouslyAcceptedKeys) {
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(3, &disk);
  auto schema = ParseCreateStatement("a bigint");
  Comparator comparator(schema.get());
  Tree tree("small", &bpm, comparator, 3, 3);
  page_id_t header;
  ASSERT_NE(bpm.NewPage(&header), nullptr);
  bpm.UnpinPage(header, true);
  for (int64_t key = 1; key <= 3; key++) {
    ASSERT_TRUE(tree.Insert(KeyOf(key), RID(key)));
  }
  EXPECT_THROW(tree.Insert(KeyOf(4), RID(4)), Exception);
  for (int64_t key = 1; key <= 3; key++) {
    std::vector<RID> values;
    ASSERT_TRUE(tree.GetValue(KeyOf(key), &values));
    ASSERT_EQ(values.size(), 1);
    EXPECT_EQ(values[0], RID(key));
  }
  std::vector<RID> missing;
  EXPECT_FALSE(tree.GetValue(KeyOf(4), &missing));
  int resident = 0;
  for (size_t i = 0; i < bpm.GetPoolSize(); i++) {
    EXPECT_EQ(bpm.GetPages()[i].GetPinCount(), 0);
    resident += bpm.GetPages()[i].GetPageId() != INVALID_PAGE_ID ? 1 : 0;
  }
  EXPECT_EQ(resident, 2);  // Only the original header and root remain; the reservation was reclaimed.
}
}  // namespace bustub
