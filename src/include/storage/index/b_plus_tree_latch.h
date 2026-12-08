//===----------------------------------------------------------------------===//
// BusTub: page-level B+ tree latch ownership.
//===----------------------------------------------------------------------===//
#pragma once

#include <algorithm>
#include <mutex>  // NOLINT
#include <unordered_set>

#include "buffer/buffer_pool_manager.h"
#include "common/exception.h"
#include "common/macros.h"
#include "common/rwlatch.h"
#include "concurrency/transaction.h"
#include "storage/page/b_plus_tree_page.h"

namespace bustub {

/** A scan releases its page and aborts on a horizontal latch conflict; callers may restart. */
class ScanConflictException : public Exception {
 public:
  ScanConflictException() : Exception(ExceptionType::EXECUTION, "B+ tree scan latch conflict: restart scan") {}
};

enum class BPlusTreeOperation { SEARCH, INSERT, DELETE };

/** Per-tree root entrance and reclamation state. This is not a whole-operation tree latch. */
class BPlusTreeLatchState {
 public:
  ReaderWriterLatch root_latch_;

  /** Retry pages whose last reader had unlatched but had not yet unpinned. */
  void Reclaim(BufferPoolManager *bpm, Transaction *transaction) {
    std::lock_guard<std::mutex> guard(retired_latch_);
    auto deleted = transaction->GetDeletedPageSet();
    retired_pages_.insert(deleted->begin(), deleted->end());
    deleted->clear();
    for (auto it = retired_pages_.begin(); it != retired_pages_.end();) {
      if (bpm->DeletePage(*it)) {
        it = retired_pages_.erase(it);
      } else {
        ++it;
      }
    }
  }

 private:
  std::mutex retired_latch_;
  std::unordered_set<page_id_t> retired_pages_;
};

/**
 * One operation owns one pin and one latch per entry in Transaction::GetPageSet().
 * A nullptr transaction uses operation-local storage. A transaction must not be
 * shared by simultaneous tree operations. Dirty pages must be marked before release.
 */
class BPlusTreeLatchContext {
 public:
  BPlusTreeLatchContext(BufferPoolManager *bpm, BPlusTreeLatchState *state, BPlusTreeOperation operation,
                        Transaction *transaction = nullptr)
      : bpm_(bpm),
        state_(state),
        operation_(operation),
        transaction_(transaction == nullptr ? &local_ : transaction),
        nested_read_(IsRead() && Page::HasThreadReadLatch()) {
    BUSTUB_ASSERT(transaction_->GetPageSet()->empty(), "tree operation already owns pages");
    if (IsRead()) {
      if (nested_read_) {
        if (!state_->root_latch_.TryRLock()) {
          throw ScanConflictException();
        }
      } else {
        state_->root_latch_.RLock();
      }
    } else {
      if (Page::HasThreadReadLatch()) {
        throw ScanConflictException();
      }
      state_->root_latch_.WLock();
    }
  }

  BPlusTreeLatchContext(const BPlusTreeLatchContext &) = delete;
  auto operator=(const BPlusTreeLatchContext &) -> BPlusTreeLatchContext & = delete;
  ~BPlusTreeLatchContext() {
    ReleasePages();
    ReleaseRoot();
    state_->Reclaim(bpm_, transaction_);
  }

  /** A write below a non-full node cannot propagate past this node. */
  static auto IsSafe(const BPlusTreePage *node, BPlusTreeOperation operation) -> bool {
    if (operation == BPlusTreeOperation::SEARCH) {
      return true;
    }
    if (operation == BPlusTreeOperation::INSERT) {
      return node->GetSize() < node->GetMaxSize();
    }
    // GetMinSize handles leaf root (1) and internal root (2) separately.
    return node->GetSize() > node->GetMinSize();
  }

  /** Fetch/latch a descendant before releasing ancestors when it is safe. */
  auto CrabTo(page_id_t page_id) -> Page * {
    Page *page = FetchAndLatch(page_id, false);
    if (IsSafe(reinterpret_cast<BPlusTreePage *>(page->GetData()), operation_)) {
      ReleasePages();
      ReleaseRoot();
    }
    transaction_->AddIntoPageSet(page);
    return page;
  }

  /** Keep ancestors; reused path pages are returned without a second latch or pin. */
  auto FetchPage(page_id_t page_id) -> Page * {
    for (Page *page : *transaction_->GetPageSet()) {
      if (page->GetPageId() == page_id) {
        return page;
      }
    }
    Page *page = FetchAndLatch(page_id, false);
    transaction_->AddIntoPageSet(page);
    return page;
  }

  /** Horizontal acquisition never waits. On nullptr, release the path and restart before mutation. */
  auto TryFetchPage(page_id_t page_id) -> Page * {
    for (Page *page : *transaction_->GetPageSet()) {
      if (page->GetPageId() == page_id) {
        return page;
      }
    }
    Page *page = FetchAndLatch(page_id, true);
    if (page != nullptr) {
      transaction_->AddIntoPageSet(page);
    }
    return page;
  }

  auto NewPage(page_id_t *page_id) -> Page * {
    BUSTUB_ASSERT(!IsRead(), "search cannot allocate a tree page");
    Page *page = bpm_->NewPage(page_id);
    if (page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree NewPage: buffer pool exhausted");
    }
    // NewPage returns a privately pinned, unpublished page. Its latch must be
    // free; a nonblocking acquisition also expresses that this is not a wait
    // edge from an old child/header to a future structural ancestor.
    const bool acquired = page->TryWLatch();
    BUSTUB_ASSERT(acquired, "a newly allocated page must have no latch owner");
    transaction_->AddIntoPageSet(page);
    MarkDirty(page);
    return page;
  }

  void MarkDirty(Page *page) {
    BUSTUB_ASSERT(!IsRead(), "search cannot dirty a tree page");
    dirty_.insert(page->GetPageId());
  }

  /** Caller has removed all incoming tree/leaf links while holding their write latches. */
  void RetirePage(Page *page) {
    BUSTUB_ASSERT(!IsRead(), "search cannot retire a tree page");
    transaction_->AddIntoDeletedPageSet(page->GetPageId());
  }

  /** Release a completed descendant while its structural parent remains write-latched. */
  void ReleasePage(Page *page) {
    auto pages = transaction_->GetPageSet();
    auto it = std::find(pages->begin(), pages->end(), page);
    BUSTUB_ASSERT(it != pages->end(), "context does not own this page");
    pages->erase(it);
    const page_id_t id = page->GetPageId();
    if (IsRead()) {
      page->RUnlatch();
    } else {
      page->WUnlatch();
    }
    bpm_->UnpinPage(id, dirty_.erase(id) != 0);
  }

  /** A prepared deletion child is safe; keep only it, preserving root publication if needed. */
  void KeepOnly(Page *keep, bool keep_root = false) {
    auto pages = transaction_->GetPageSet();
    BUSTUB_ASSERT(std::find(pages->begin(), pages->end(), keep) != pages->end(), "context must own the child");
    while (pages->size() > 1) {
      ReleasePage(pages->front() == keep ? pages->back() : pages->front());
    }
    if (!keep_root && IsSafe(reinterpret_cast<BPlusTreePage *>(keep->GetData()), operation_)) {
      ReleaseRoot();
    }
  }

  /** Transfer the final read-latched leaf and its pin to GetValue or the iterator. */
  auto TakeLeaf() -> Page * {
    auto pages = transaction_->GetPageSet();
    BUSTUB_ASSERT(IsRead() && pages->size() == 1, "expected one read-latched leaf");
    Page *page = pages->back();
    pages->pop_back();
    return page;
  }

  auto HoldsRoot() const -> bool { return root_held_; }

  auto HoldsRootWrite() const -> bool { return root_held_ && !IsRead(); }

  void ReleaseRoot() {
    if (root_held_) {
      if (IsRead()) {
        state_->root_latch_.RUnlock();
      } else {
        state_->root_latch_.WUnlock();
      }
      root_held_ = false;
    }
  }

 private:
  auto IsRead() const -> bool { return operation_ == BPlusTreeOperation::SEARCH; }

  auto FetchAndLatch(page_id_t page_id, bool try_only) -> Page * {
    Page *page = bpm_->FetchPage(page_id);
    if (page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree FetchPage: buffer pool exhausted");
    }
    if (try_only || nested_read_) {
      const bool acquired = IsRead() ? page->TryRLatch() : page->TryWLatch();
      if (!acquired) {
        bpm_->UnpinPage(page_id, false);
        if (nested_read_) {
          throw ScanConflictException();
        }
        return nullptr;
      }
    } else if (IsRead()) {
      page->RLatch();
    } else {
      page->WLatch();
    }
    return page;
  }

  void ReleasePages() {
    auto pages = transaction_->GetPageSet();
    while (!pages->empty()) {
      Page *page = pages->back();
      pages->pop_back();
      const page_id_t page_id = page->GetPageId();
      if (IsRead()) {
        page->RUnlatch();
      } else {
        page->WUnlatch();
      }
      bpm_->UnpinPage(page_id, dirty_.erase(page_id) != 0);
    }
  }

  BufferPoolManager *bpm_;
  BPlusTreeLatchState *state_;
  BPlusTreeOperation operation_;
  Transaction local_{0};
  Transaction *transaction_;
  bool root_held_{true};
  bool nested_read_;
  std::unordered_set<page_id_t> dirty_;
};

}  // namespace bustub
