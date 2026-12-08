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
INDEXITERATOR_TYPE::IndexIterator(BufferPoolManager *buffer_pool_manager, Page *page, int index)
    : buffer_pool_manager_(buffer_pool_manager), page_(page), index_(index) {}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::~IndexIterator() {
  if (page_ != nullptr && buffer_pool_manager_ != nullptr) {
    buffer_pool_manager_->UnpinPage(page_->GetPageId(), false);
    page_ = nullptr;
  }
}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(INDEXITERATOR_TYPE &&other) noexcept
    : buffer_pool_manager_(other.buffer_pool_manager_), page_(other.page_), index_(other.index_) {
  other.buffer_pool_manager_ = nullptr;
  other.page_ = nullptr;
  other.index_ = 0;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator=(INDEXITERATOR_TYPE &&other) noexcept -> INDEXITERATOR_TYPE & {
  if (this != &other) {
    if (page_ != nullptr && buffer_pool_manager_ != nullptr) {
      buffer_pool_manager_->UnpinPage(page_->GetPageId(), false);
    }
    buffer_pool_manager_ = other.buffer_pool_manager_;
    page_ = other.page_;
    index_ = other.index_;
    other.buffer_pool_manager_ = nullptr;
    other.page_ = nullptr;
    other.index_ = 0;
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
  auto *leaf_page = reinterpret_cast<LeafPage *>(page_->GetData());
  ++index_;
  while (index_ >= leaf_page->GetSize()) {
    page_id_t next_page_id = leaf_page->GetNextPageId();
    if (next_page_id == INVALID_PAGE_ID) {
      buffer_pool_manager_->UnpinPage(page_->GetPageId(), false);
      buffer_pool_manager_ = nullptr;
      page_ = nullptr;
      index_ = 0;
      return *this;
    }
    Page *next_page = buffer_pool_manager_->FetchPage(next_page_id);
    if (next_page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree iterator FetchPage: buffer pool exhausted");
    }
    buffer_pool_manager_->UnpinPage(page_->GetPageId(), false);
    page_ = next_page;
    index_ = 0;
    leaf_page = reinterpret_cast<LeafPage *>(page_->GetData());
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
