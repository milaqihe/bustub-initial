//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/index/index_iterator.h
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
/**
 * index_iterator.h
 * For range scan of b+ tree
 */
#pragma once

#include <utility>

#include "buffer/buffer_pool_manager.h"
#include "common/exception.h"
#include "storage/index/b_plus_tree_latch.h"
#include "storage/page/b_plus_tree_leaf_page.h"

namespace bustub {

#define INDEXITERATOR_TYPE IndexIterator<KeyType, ValueType, KeyComparator>

INDEX_TEMPLATE_ARGUMENTS
class IndexIterator {
  using LeafPage = BPlusTreeLeafPage<KeyType, ValueType, KeyComparator>;

 public:
  IndexIterator();
  IndexIterator(BufferPoolManager *buffer_pool_manager, Page *page, int index, bool read_latched = false);
  ~IndexIterator();  // NOLINT

  IndexIterator(const IndexIterator &other) = delete;
  auto operator=(const IndexIterator &other) -> IndexIterator & = delete;
  IndexIterator(IndexIterator &&other) noexcept;
  auto operator=(IndexIterator &&other) noexcept -> IndexIterator &;

  auto IsEnd() -> bool;

  auto operator*() -> const MappingType &;

  auto operator++() -> IndexIterator &;

  auto operator==(const IndexIterator &itr) const -> bool;

  auto operator!=(const IndexIterator &itr) const -> bool;

 private:
  void Release();

  BufferPoolManager *buffer_pool_manager_{nullptr};
  Page *page_{nullptr};
  int index_{0};
  bool read_latched_{false};
};

}  // namespace bustub
