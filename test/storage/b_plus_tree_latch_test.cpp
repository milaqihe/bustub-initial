//===----------------------------------------------------------------------===//
// BusTub: concurrency foundations, independent of the pending insert/delete modules.
//===----------------------------------------------------------------------===//
#include <atomic>
#include <future>  // NOLINT
#include <thread>  // NOLINT
#include <vector>

#include "buffer/buffer_pool_manager_instance.h"
#include "gtest/gtest.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"
#include "storage/page/header_page.h"
#include "test_util.h"  // NOLINT

namespace bustub {

class BPlusTreeConcurrencyTest : public ::testing::Test {
 protected:
  using Key = GenericKey<8>;
  using Comparator = GenericComparator<8>;
  using Tree = BPlusTree<Key, RID, Comparator>;
  using Leaf = BPlusTreeLeafPage<Key, RID, Comparator>;
  using Internal = BPlusTreeInternalPage<Key, page_id_t, Comparator>;
  using Context = BPlusTreeLatchContext;
  using Operation = BPlusTreeOperation;

  auto KeyOf(int64_t value) -> Key {
    Key key;
    key.SetFromInteger(value);
    return key;
  }

  void SetUp() override {
    page_id_t id;
    Page *header = bpm_.NewPage(&id);
    ASSERT_NE(header, nullptr);
    ASSERT_EQ(id, HEADER_PAGE_ID);
    bpm_.UnpinPage(id, true);
  }

  auto State() -> BPlusTreeLatchState * { return &tree_.latch_state_; }
  void SetRoot(page_id_t page_id, Context *context) { tree_.SetRootPageId(page_id, context); }
  auto Find(int64_t key, Context *context) -> Page * { return tree_.FindLeafPage(KeyOf(key), context); }

  void BuildTree() {
    Context context(&bpm_, State(), Operation::INSERT);
    Page *root = context.NewPage(&root_);
    Page *left = context.NewPage(&left_);
    Page *right = context.NewPage(&right_);
    auto *left_node = reinterpret_cast<Leaf *>(left->GetData());
    auto *right_node = reinterpret_cast<Leaf *>(right->GetData());
    left_node->Init(left_, root_, 4);
    right_node->Init(right_, root_, 4);
    left_node->Insert(KeyOf(10), RID(10), comparator_);
    left_node->Insert(KeyOf(20), RID(20), comparator_);
    right_node->Insert(KeyOf(50), RID(50), comparator_);
    right_node->Insert(KeyOf(60), RID(60), comparator_);
    left_node->SetNextPageId(right_);
    auto *root_node = reinterpret_cast<Internal *>(root->GetData());
    root_node->Init(root_, INVALID_PAGE_ID, 4);
    root_node->PopulateNewRoot(left_, KeyOf(50), right_);
    tree_.SetRootPageId(root_, &context, 1);
  }

  void MakePathUnsafe() {
    Context context(&bpm_, State(), Operation::INSERT);
    Page *root = context.FetchPage(root_);
    reinterpret_cast<Internal *>(root->GetData())->SetMaxSize(2);
    context.MarkDirty(root);
    Page *left = context.FetchPage(left_);
    reinterpret_cast<Leaf *>(left->GetData())->SetMaxSize(2);
    context.MarkDirty(left);
  }

  auto AllUnpinned() -> bool {
    for (size_t i = 0; i < bpm_.GetPoolSize(); i++) {
      if (bpm_.GetPages()[i].GetPinCount() != 0) {
        return false;
      }
    }
    return true;
  }

  DiskManagerUnlimitedMemory disk_;
  BufferPoolManagerInstance bpm_{16, &disk_};
  std::unique_ptr<Schema> schema_{ParseCreateStatement("a bigint")};
  Comparator comparator_{schema_.get()};
  Tree tree_{"concurrency", &bpm_, comparator_, 4, 4};
  page_id_t root_{INVALID_PAGE_ID};
  page_id_t left_{INVALID_PAGE_ID};
  page_id_t right_{INVALID_PAGE_ID};
};

TEST_F(BPlusTreeConcurrencyTest, EmptyAndRootMetadata) {
  EXPECT_TRUE(tree_.IsEmpty());
  EXPECT_EQ(tree_.GetRootPageId(), INVALID_PAGE_ID);
  EXPECT_EQ(tree_.FindLeafPageRead(KeyOf(10)), nullptr);
  std::vector<RID> values;
  EXPECT_FALSE(tree_.GetValue(KeyOf(10), &values));
  BuildTree();
  EXPECT_FALSE(tree_.IsEmpty());
  EXPECT_EQ(tree_.GetRootPageId(), root_);
  auto *page = bpm_.FetchPage(HEADER_PAGE_ID);
  page->RLatch();
  page_id_t recorded;
  EXPECT_TRUE(reinterpret_cast<HeaderPage *>(page->GetData())->GetRootId("concurrency", &recorded));
  EXPECT_EQ(recorded, root_);
  page->RUnlatch();
  bpm_.UnpinPage(HEADER_PAGE_ID, false);
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, SafetyBoundariesAndRootExceptions) {
  Page storage;
  auto *node = reinterpret_cast<Leaf *>(storage.GetData());
  node->Init(10, 20, 4);
  node->SetSize(2);
  EXPECT_TRUE(Context::IsSafe(node, Operation::INSERT));
  EXPECT_FALSE(Context::IsSafe(node, Operation::DELETE));
  node->SetSize(4);
  EXPECT_FALSE(Context::IsSafe(node, Operation::INSERT));
  EXPECT_TRUE(Context::IsSafe(node, Operation::DELETE));
  node->SetParentPageId(INVALID_PAGE_ID);
  node->SetSize(1);
  EXPECT_FALSE(Context::IsSafe(node, Operation::DELETE));
  node->SetSize(2);
  EXPECT_TRUE(Context::IsSafe(node, Operation::DELETE));
  auto *internal = reinterpret_cast<Internal *>(storage.GetData());
  internal->Init(10, INVALID_PAGE_ID, 5);
  internal->SetSize(2);
  EXPECT_FALSE(Context::IsSafe(internal, Operation::DELETE));
  internal->SetSize(3);
  EXPECT_TRUE(Context::IsSafe(internal, Operation::DELETE));
  EXPECT_TRUE(Context::IsSafe(internal, Operation::SEARCH));
}

TEST_F(BPlusTreeConcurrencyTest, ReadTraversalTransfersExactlyOneLatchAndPin) {
  BuildTree();
  Page *page = tree_.FindLeafPageRead(KeyOf(10));
  ASSERT_NE(page, nullptr);
  EXPECT_EQ(page->GetPageId(), left_);
  EXPECT_EQ(page->GetPinCount(), 1);
  auto writer = std::async(std::launch::async, [page] {
    const bool acquired = page->TryWLatch();
    if (acquired) {
      page->WUnlatch();
    }
    return acquired;
  });
  EXPECT_FALSE(writer.get());
  page->RUnlatch();
  bpm_.UnpinPage(left_, false);
  page = tree_.FindLeafPageRead(KeyOf(100), true);
  EXPECT_EQ(page->GetPageId(), left_);
  page->RUnlatch();
  bpm_.UnpinPage(left_, false);
  std::vector<RID> values;
  EXPECT_TRUE(tree_.GetValue(KeyOf(60), &values));
  ASSERT_EQ(values.size(), 1);
  EXPECT_EQ(values[0], RID(60));
  EXPECT_FALSE(tree_.GetValue(KeyOf(40), &values));
  EXPECT_EQ(values.size(), 1);
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, SafeChildReleasesAncestorsAndRoot) {
  BuildTree();
  Transaction transaction(1);
  {
    Context context(&bpm_, State(), Operation::INSERT, &transaction);
    Page *leaf = Find(10, &context);
    EXPECT_FALSE(context.HoldsRoot());
    ASSERT_EQ(transaction.GetPageSet()->size(), 1);
    EXPECT_EQ(transaction.GetPageSet()->back(), leaf);
    auto other = std::async(std::launch::async, [this] {
      Context context(&bpm_, State(), Operation::INSERT);
      return Find(60, &context)->GetPageId();
    });
    EXPECT_EQ(other.get(), right_);
    // A second operation entered and locked the other leaf while this leaf stayed locked.
    EXPECT_EQ(context.FetchPage(left_), leaf);
    EXPECT_EQ(leaf->GetPinCount(), 1);
  }
  EXPECT_TRUE(transaction.GetPageSet()->empty());
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, UnsafePathRetainsRootAndAncestors) {
  BuildTree();
  MakePathUnsafe();
  Transaction transaction(1);
  {
    Context context(&bpm_, State(), Operation::INSERT, &transaction);
    EXPECT_EQ(Find(10, &context)->GetPageId(), left_);
    EXPECT_TRUE(context.HoldsRoot());
    ASSERT_EQ(transaction.GetPageSet()->size(), 2);
    auto try_root = std::async(std::launch::async, [this] {
      const bool acquired = State()->root_latch_.TryWLock();
      if (acquired) {
        State()->root_latch_.WUnlock();
      }
      return acquired;
    });
    EXPECT_FALSE(try_root.get());
  }
  EXPECT_TRUE(transaction.GetPageSet()->empty());
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, DirtyWriteSurvivesEviction) {
  BuildTree();
  {
    Context context(&bpm_, State(), Operation::INSERT);
    auto *page = Find(10, &context);
    auto *leaf = reinterpret_cast<Leaf *>(page->GetData());
    leaf->Insert(KeyOf(30), RID(30), comparator_);
    context.MarkDirty(page);
  }
  // More pages than frames force the dirty leaf out of the buffer pool.
  for (int i = 0; i < 32; i++) {
    page_id_t id;
    auto *page = bpm_.NewPage(&id);
    ASSERT_NE(page, nullptr);
    bpm_.UnpinPage(id, true);
  }
  std::vector<RID> values;
  EXPECT_TRUE(tree_.GetValue(KeyOf(30), &values));
  ASSERT_EQ(values.size(), 1);
  EXPECT_EQ(values[0], RID(30));
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, NoWaitSiblingFailureReleasesItsPin) {
  BuildTree();
  Page *right = bpm_.FetchPage(right_);
  std::promise<void> held;
  std::promise<void> release;
  auto can_release = release.get_future();
  std::thread holder([&] {
    right->WLatch();
    held.set_value();
    can_release.wait();
    right->WUnlatch();
  });
  held.get_future().wait();
  {
    Context context(&bpm_, State(), Operation::DELETE);
    EXPECT_EQ(context.TryFetchPage(right_), nullptr);
    EXPECT_EQ(right->GetPinCount(), 1);
  }
  release.set_value();
  holder.join();
  bpm_.UnpinPage(right_, false);
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, RetiredPageRemainsPendingUntilLastPinIsReleased) {
  page_id_t id;
  Page *external = bpm_.NewPage(&id);
  ASSERT_NE(external, nullptr);
  Transaction transaction(1);
  {
    Context context(&bpm_, State(), Operation::DELETE, &transaction);
    auto *page = context.FetchPage(id);
    context.RetirePage(page);
  }
  EXPECT_EQ(external->GetPageId(), id);
  EXPECT_EQ(external->GetPinCount(), 1);
  EXPECT_TRUE(transaction.GetDeletedPageSet()->empty());
  bpm_.UnpinPage(id, false);
  { Context next(&bpm_, State(), Operation::SEARCH); }
  EXPECT_EQ(external->GetPageId(), INVALID_PAGE_ID);
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, FetchFailureUnwindsHeldLatchesAndPins) {
  BuildTree();
  Transaction transaction(1);
  std::vector<page_id_t> pinned;
  {
    Context context(&bpm_, State(), Operation::INSERT, &transaction);
    context.FetchPage(root_);
    for (size_t i = 1; i < bpm_.GetPoolSize(); i++) {
      page_id_t id;
      ASSERT_NE(bpm_.NewPage(&id), nullptr);
      pinned.push_back(id);
    }
    EXPECT_THROW(context.FetchPage(left_), Exception);
  }
  for (page_id_t id : pinned) {
    bpm_.UnpinPage(id, false);
  }
  EXPECT_TRUE(transaction.GetPageSet()->empty());
  EXPECT_TRUE(AllUnpinned());
  std::vector<RID> values;
  EXPECT_TRUE(tree_.GetValue(KeyOf(10), &values));
}

TEST_F(BPlusTreeConcurrencyTest, ConcurrentRootPublicationAndReaders) {
  BuildTree();
  page_id_t alternate;
  {
    Context context(&bpm_, State(), Operation::INSERT);
    auto *page = context.NewPage(&alternate);
    auto *leaf = reinterpret_cast<Leaf *>(page->GetData());
    leaf->Init(alternate, INVALID_PAGE_ID, 4);
    leaf->Insert(KeyOf(10), RID(10), comparator_);
  }
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  workers.emplace_back([&] {
    for (int i = 0; i < 200; i++) {
      Context context(&bpm_, State(), Operation::INSERT);
      SetRoot(i % 2 == 0 ? alternate : root_, &context);
    }
  });
  for (int reader = 0; reader < 4; reader++) {
    workers.emplace_back([&] {
      for (int i = 0; i < 200; i++) {
        std::vector<RID> values;
        if (tree_.IsEmpty() || !tree_.GetValue(KeyOf(10), &values) || values.size() != 1 || !(values[0] == RID(10))) {
          failures++;
        }
      }
    });
  }
  for (auto &worker : workers) {
    worker.join();
  }
  EXPECT_EQ(failures.load(), 0);
  EXPECT_EQ(tree_.GetRootPageId(), root_);
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, ParallelReadersAndLeafWriters) {
  BuildTree();
  std::atomic<bool> start{false};
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 8; worker++) {
    workers.emplace_back([&, worker] {
      Transaction transaction(worker);
      while (!start.load()) {
        std::this_thread::yield();
      }
      for (int i = 0; i < 200; i++) {
        if (worker < 2) {
          Context context(&bpm_, State(), Operation::INSERT, &transaction);
          Page *page = Find(worker == 0 ? 10 : 50, &context);
          auto *leaf = reinterpret_cast<Leaf *>(page->GetData());
          const int64_t temporary = worker == 0 ? 30 : 70;
          leaf->Insert(KeyOf(temporary), RID(temporary), comparator_);
          RID value;
          if (!leaf->Lookup(KeyOf(temporary), &value, comparator_) || !(value == RID(temporary))) {
            failures++;
          }
          leaf->RemoveAndDeleteRecord(KeyOf(temporary), comparator_);
          context.MarkDirty(page);
        } else {
          std::vector<RID> values;
          const int64_t key = worker % 2 == 0 ? 10 : 60;
          if (!tree_.GetValue(KeyOf(key), &values, &transaction) || values.size() != 1 || !(values[0] == RID(key))) {
            failures++;
          }
        }
        if (!transaction.GetPageSet()->empty()) {
          failures++;
        }
      }
    });
  }
  start = true;
  for (auto &worker : workers) {
    worker.join();
  }
  EXPECT_EQ(failures.load(), 0);
  EXPECT_TRUE(AllUnpinned());
}

TEST_F(BPlusTreeConcurrencyTest, NestedReadsDoNotWaitForRootWhileHoldingIteratorLeaf) {
  BuildTree();
  {
    auto iterator = tree_.Begin();
    ASSERT_FALSE(iterator.IsEnd());
    std::promise<void> held;
    std::promise<void> release;
    auto can_release = release.get_future();
    std::thread root_writer([&] {
      State()->root_latch_.WLock();
      held.set_value();
      can_release.wait();
      State()->root_latch_.WUnlock();
    });
    held.get_future().wait();
    EXPECT_THROW(tree_.Begin(KeyOf(60)), ScanConflictException);
    std::vector<RID> values;
    EXPECT_THROW(tree_.GetValue(KeyOf(60), &values), ScanConflictException);
    EXPECT_THROW(tree_.IsEmpty(), ScanConflictException);
    EXPECT_THROW(tree_.GetRootPageId(), ScanConflictException);
    EXPECT_THROW(tree_.Insert(KeyOf(15), RID(15)), ScanConflictException);
    EXPECT_EQ((*iterator).first.ToString(), 10);
    release.set_value();
    root_writer.join();
  }
  EXPECT_FALSE(Page::HasThreadReadLatch());
  EXPECT_TRUE(AllUnpinned());
}

}  // namespace bustub
