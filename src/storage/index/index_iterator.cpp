//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/index/index_iterator.cpp
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
/**
 * index_iterator.cpp
 */
#include <cassert>
#include <utility>

#include "common/exception.h"
#include "storage/index/index_iterator.h"

namespace bustub {

/*
 * NOTE: you can change the destructor/constructor method here
 * set a default input value and remove NOLINT
 * don't forget to change the header file.
 */
INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator() = default;

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(BufferPoolManager *buffer_pool_manager, Page *page, int index, bool read_latched)
    : buffer_pool_manager_(buffer_pool_manager), page_(page), index_(index), read_latched_(read_latched) {}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::~IndexIterator() { Release(); }

INDEX_TEMPLATE_ARGUMENTS
void INDEXITERATOR_TYPE::Release() {
  if (page_ != nullptr) {
    const page_id_t id = page_->GetPageId();
    if (read_latched_) {
      page_->RUnlatch();
    }
    buffer_pool_manager_->UnpinPage(id, false);
  }
  buffer_pool_manager_ = nullptr;
  page_ = nullptr;
  index_ = 0;
  read_latched_ = false;
}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(INDEXITERATOR_TYPE &&other) noexcept
    : buffer_pool_manager_(std::exchange(other.buffer_pool_manager_, nullptr)),
      page_(std::exchange(other.page_, nullptr)),
      index_(std::exchange(other.index_, 0)),
      read_latched_(std::exchange(other.read_latched_, false)) {}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator=(INDEXITERATOR_TYPE &&other) noexcept -> INDEXITERATOR_TYPE & {
  if (this != &other) {
    Release();
    buffer_pool_manager_ = std::exchange(other.buffer_pool_manager_, nullptr);
    page_ = std::exchange(other.page_, nullptr);
    index_ = std::exchange(other.index_, 0);
    read_latched_ = std::exchange(other.read_latched_, false);
  }
  return *this;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::IsEnd() -> bool { return page_ == nullptr; }

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator*() -> const MappingType & {
  assert(page_ != nullptr);
  auto *leaf_page = reinterpret_cast<LeafPage *>(page_->GetData());
  return leaf_page->GetItem(index_);
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator++() -> INDEXITERATOR_TYPE & {
  if (page_ == nullptr) {
    return *this;
  }
  auto *leaf = reinterpret_cast<LeafPage *>(page_->GetData());
  ++index_;
  while (index_ >= leaf->GetSize()) {
    const page_id_t next_id = leaf->GetNextPageId();
    if (next_id == INVALID_PAGE_ID) {
      Release();
      return *this;
    }
    Page *next = buffer_pool_manager_->FetchPage(next_id);
    if (next == nullptr) {
      Release();
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree iterator FetchPage: buffer pool exhausted");
    }
    const bool latched = read_latched_;
    if (latched && !next->TryRLatch()) {
      buffer_pool_manager_->UnpinPage(next_id, false);
      Release();
      throw ScanConflictException();
    }
    const page_id_t previous_id = page_->GetPageId();
    if (latched) {
      page_->RUnlatch();
    }
    buffer_pool_manager_->UnpinPage(previous_id, false);
    page_ = next;
    index_ = 0;
    leaf = reinterpret_cast<LeafPage *>(page_->GetData());
  }
  return *this;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator==(const IndexIterator &itr) const -> bool {
  return page_ == itr.page_ && index_ == itr.index_;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator!=(const IndexIterator &itr) const -> bool { return !(*this == itr); }

template class IndexIterator<GenericKey<4>, RID, GenericComparator<4>>;
template class IndexIterator<GenericKey<8>, RID, GenericComparator<8>>;
template class IndexIterator<GenericKey<16>, RID, GenericComparator<16>>;
template class IndexIterator<GenericKey<32>, RID, GenericComparator<32>>;
template class IndexIterator<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
