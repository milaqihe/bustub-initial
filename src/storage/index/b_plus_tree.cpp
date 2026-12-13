#include <string>

#include "common/exception.h"
#include "common/logger.h"
#include "common/rid.h"
#include "storage/index/b_plus_tree.h"
#include "storage/page/header_page.h"

namespace bustub {
INDEX_TEMPLATE_ARGUMENTS
BPLUSTREE_TYPE::BPlusTree(std::string name, BufferPoolManager *buffer_pool_manager, const KeyComparator &comparator,
                          int leaf_max_size, int internal_max_size)
    : index_name_(std::move(name)),
      root_page_id_(INVALID_PAGE_ID),
      buffer_pool_manager_(buffer_pool_manager),
      comparator_(comparator),
      leaf_max_size_(leaf_max_size),
      internal_max_size_(internal_max_size) {}

/*
 * Helper function to decide whether current b+tree is empty
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::IsEmpty() const -> bool {
  BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, BPlusTreeOperation::SEARCH);
  return root_page_id_ == INVALID_PAGE_ID;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPage(const KeyType &key, bool leftmost) -> Page * {
  return FindLeafPageRead(key, leftmost);
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPageRead(const KeyType &key, bool leftmost) -> Page * {
  BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, BPlusTreeOperation::SEARCH);
  if (FindLeafPage(key, &context, leftmost) == nullptr) {
    return nullptr;
  }
  return context.TakeLeaf();
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPage(const KeyType &key, BPlusTreeLatchContext *context, bool leftmost) -> Page * {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return nullptr;
  }
  Page *page = context->CrabTo(root_page_id_);
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *internal = reinterpret_cast<InternalPage *>(node);
    const page_id_t child = leftmost ? internal->ValueAt(0) : internal->Lookup(key, comparator_);
    page = context->CrabTo(child);
    node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  }
  return page;
}

/*****************************************************************************
 * SEARCH
 *****************************************************************************/
/*
 * Return the only value that associated with input key
 * This method is used for point query
 * @return : true means key exists
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetValue(const KeyType &key, std::vector<ValueType> *result, Transaction *transaction) -> bool {
  BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, BPlusTreeOperation::SEARCH, transaction);
  Page *page = FindLeafPage(key, &context);
  if (page == nullptr) {
    return false;
  }
  ValueType value;
  const bool found = reinterpret_cast<LeafPage *>(page->GetData())->Lookup(key, &value, comparator_);
  if (found) {
    result->push_back(value);
  }
  return found;
}

/*****************************************************************************
 * INSERTION
 *****************************************************************************/
/*
 * Insert constant key & value pair into b+ tree
 * if current tree is empty, start new tree, update root page id and insert
 * entry, otherwise insert into leaf page.
 * @return: since we only support unique key, if user try to insert duplicate
 * keys return false, otherwise return true.
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value, Transaction *transaction) -> bool {
  // Reserve the header frame without taking its latch. Metadata is locked last,
  // after all structural pages, when SetRootPageId publishes the new root.
  struct HeaderPin {
    BufferPoolManager *bpm_;
    Page *page_{nullptr};
    void Reserve() {
      page_ = bpm_->FetchPage(HEADER_PAGE_ID);
      if (page_ == nullptr) {
        throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree header reservation: buffer pool exhausted");
      }
    }
    ~HeaderPin() {
      if (page_ != nullptr) {
        bpm_->UnpinPage(HEADER_PAGE_ID, false);
      }
    }
  } header{buffer_pool_manager_};
  BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, BPlusTreeOperation::INSERT, transaction);
  if (root_page_id_ == INVALID_PAGE_ID) {
    // Reserve frames before publishing an empty tree's first root.
    header.Reserve();
    page_id_t id;
    Page *page = context.NewPage(&id);
    auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
    leaf->Init(id, INVALID_PAGE_ID, leaf_max_size_);
    leaf->Insert(key, value, comparator_);
    SetRootPageId(id, &context, 1);
    return true;
  }

  Page *left_page = FindLeafPage(key, &context);
  auto *leaf = reinterpret_cast<LeafPage *>(left_page->GetData());
  ValueType existing;
  if (leaf->Lookup(key, &existing, comparator_)) {
    return false;
  }
  if (leaf->GetSize() < leaf->GetMaxSize()) {
    leaf->Insert(key, value, comparator_);
    context.MarkDirty(left_page);
    return true;
  }

  // Reserve the split chain before changing any existing record. Unsafe ancestors
  // remain in the transaction's page set; the first non-full ancestor stops propagation.
  int internal_splits = 0;
  page_id_t ancestor = leaf->GetParentPageId();
  while (ancestor != INVALID_PAGE_ID) {
    auto *node = reinterpret_cast<InternalPage *>(context.FetchPage(ancestor)->GetData());
    if (node->GetSize() < node->GetMaxSize()) {
      break;
    }
    internal_splits++;
    ancestor = node->GetParentPageId();
  }
  const bool grows_root = ancestor == INVALID_PAGE_ID;
  if (grows_root) {
    header.Reserve();
  }
  struct SplitReservation {
    BPlusTreeLatchContext *context_;
    std::vector<Page *> pages_;
    bool published_{false};
    ~SplitReservation() {
      if (!published_) {
        for (Page *page : pages_) {
          context_->RetirePage(page);
        }
      }
    }
  } reservation{&context, {}};
  for (int i = 0; i < 1 + internal_splits + static_cast<int>(grows_root); i++) {
    page_id_t id;
    reservation.pages_.push_back(context.NewPage(&id));
  }
  reservation.published_ = true;
  size_t next_reserved = 0;
  Page *right_page = reservation.pages_[next_reserved++];
  auto *right_leaf = reinterpret_cast<LeafPage *>(right_page->GetData());
  right_leaf->Init(right_page->GetPageId(), leaf->GetParentPageId(), leaf_max_size_);
  leaf->MoveHalfTo(right_leaf);
  KeyType separator = right_leaf->KeyAt(0);
  (comparator_(key, separator) < 0 ? leaf : right_leaf)->Insert(key, value, comparator_);
  context.MarkDirty(left_page);

  while (true) {
    auto *left_node = reinterpret_cast<BPlusTreePage *>(left_page->GetData());
    auto *right_node = reinterpret_cast<BPlusTreePage *>(right_page->GetData());
    const page_id_t parent_id = left_node->GetParentPageId();
    if (parent_id == INVALID_PAGE_ID) {
      Page *root_page = reservation.pages_[next_reserved++];
      auto *root = reinterpret_cast<InternalPage *>(root_page->GetData());
      root->Init(root_page->GetPageId(), INVALID_PAGE_ID, internal_max_size_);
      root->PopulateNewRoot(left_page->GetPageId(), separator, right_page->GetPageId());
      left_node->SetParentPageId(root_page->GetPageId());
      right_node->SetParentPageId(root_page->GetPageId());
      context.MarkDirty(left_page);
      context.MarkDirty(right_page);
      SetRootPageId(root_page->GetPageId(), &context);
      return true;
    }

    Page *parent_page = context.FetchPage(parent_id);
    auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());
    if (parent->GetSize() < parent->GetMaxSize()) {
      parent->InsertNodeAfter(left_page->GetPageId(), separator, right_page->GetPageId());
      right_node->SetParentPageId(parent_id);
      context.MarkDirty(parent_page);
      context.MarkDirty(right_page);
      return true;
    }

    // Merge the pending separator in temporary memory rather than overflowing a
    // physical page. For max_size=3, four children split 2+2 instead of 1+3.
    std::vector<std::pair<KeyType, page_id_t>> items;
    for (int i = 0; i < parent->GetSize(); i++) {
      items.emplace_back(parent->KeyAt(i), parent->ValueAt(i));
      if (parent->ValueAt(i) == left_page->GetPageId()) {
        items.emplace_back(separator, right_page->GetPageId());
      }
    }
    BUSTUB_ASSERT(items.size() == static_cast<size_t>(parent->GetSize() + 1), "split child missing from parent");
    const size_t middle = items.size() / 2;
    const KeyType promoted = items[middle].first;
    const page_id_t grandparent_page_id = parent->GetParentPageId();
    Page *sibling_page = reservation.pages_[next_reserved++];
    auto *sibling = reinterpret_cast<InternalPage *>(sibling_page->GetData());
    parent->Init(parent_page->GetPageId(), grandparent_page_id, internal_max_size_);
    sibling->Init(sibling_page->GetPageId(), grandparent_page_id, internal_max_size_);
    parent->PopulateNewRoot(items[0].second, items[1].first, items[1].second);
    for (size_t i = 2; i < middle; i++) {
      parent->InsertNodeAfter(items[i - 1].second, items[i].first, items[i].second);
    }
    parent->SetSize(static_cast<int>(middle));
    sibling->PopulateNewRoot(items[middle].second, items[middle + 1].first, items[middle + 1].second);
    for (size_t i = middle + 2; i < items.size(); i++) {
      sibling->InsertNodeAfter(items[i - 1].second, items[i].first, items[i].second);
    }
    context.MarkDirty(parent_page);
    const page_id_t left_id = left_page->GetPageId();
    const page_id_t right_id = right_page->GetPageId();
    for (size_t i = 0; i < items.size(); i++) {
      const page_id_t destination = i < middle ? parent_id : sibling_page->GetPageId();
      if (items[i].second == left_id) {
        left_node->SetParentPageId(destination);
      } else if (items[i].second == right_id) {
        right_node->SetParentPageId(destination);
      }
    }
    context.MarkDirty(left_page);
    context.MarkDirty(right_page);
    // The parent pair remains locked until its separator has been published in
    // the next ancestor. Completed children can now release their pins.
    context.ReleasePage(left_page);
    context.ReleasePage(right_page);
    for (size_t i = middle; i < items.size(); i++) {
      const page_id_t child_id = items[i].second;
      if (child_id == left_id || child_id == right_id) {
        continue;
      }
      Page *child = context.FetchPage(child_id);
      reinterpret_cast<BPlusTreePage *>(child->GetData())->SetParentPageId(sibling_page->GetPageId());
      context.MarkDirty(child);
      context.ReleasePage(child);
    }
    left_page = parent_page;
    right_page = sibling_page;
    separator = promoted;
  }
}

/*****************************************************************************
 * REMOVE
 *****************************************************************************/
/*
 * Delete key & value pair associated with input key
 * If current tree is empty, return immediately.
 * If not, User needs to first find the right leaf page as deletion target, then
 * delete entry from leaf page. Remember to deal with redistribute or merge if
 * necessary.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Remove(const KeyType &key, Transaction *transaction) {
  // Prepare minimum-size children before descending. Borrow/merge rules follow
  // member 3's deletion implementation; the prepared child cannot underflow
  // after this deletion, so ancestors can release their latches and pins.
  while (true) {
    struct HeaderPin {
      BufferPoolManager *bpm_;
      bool pinned_{false};
      void Reserve() {
        Page *page = bpm_->FetchPage(HEADER_PAGE_ID);
        if (page == nullptr) {
          throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree delete header reservation: buffer pool exhausted");
        }
        pinned_ = true;
      }
      ~HeaderPin() {
        if (pinned_) {
          bpm_->UnpinPage(HEADER_PAGE_ID, false);
        }
      }
    } header{buffer_pool_manager_};
    BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, BPlusTreeOperation::DELETE, transaction);
    if (root_page_id_ == INVALID_PAGE_ID) {
      return;
    }
    Page *current_page = context.CrabTo(root_page_id_);
    auto *current = reinterpret_cast<BPlusTreePage *>(current_page->GetData());
    if (!BPlusTreeLatchContext::IsSafe(current, BPlusTreeOperation::DELETE)) {
      header.Reserve();
    }
    bool root_changed = false;
    bool retry = false;
    while (!current->IsLeafPage()) {
      auto *parent = reinterpret_cast<InternalPage *>(current);
      const page_id_t child_id = parent->Lookup(key, comparator_);
      Page *child_page = context.FetchPage(child_id);
      auto *child = reinterpret_cast<BPlusTreePage *>(child_page->GetData());
      const int index = parent->ValueIndex(child_id);
      BUSTUB_ASSERT(index >= 0, "delete path child must occur in parent");
      if (child->GetSize() <= child->GetMinSize()) {
        BUSTUB_ASSERT(parent->GetSize() >= 2, "prepared internal node must have a sibling for its child");
        const bool use_left = index > 0;
        const int sibling_index = use_left ? index - 1 : index + 1;
        Page *sibling_page = context.TryFetchPage(parent->ValueAt(sibling_index));
        if (sibling_page == nullptr) {
          retry = true;
          break;
        }
        auto *sibling = reinterpret_cast<BPlusTreePage *>(sibling_page->GetData());
        if (sibling->GetSize() > sibling->GetMinSize()) {
          page_id_t moved_child = INVALID_PAGE_ID;
          if (child->IsLeafPage()) {
            auto *leaf = reinterpret_cast<LeafPage *>(child);
            auto *donor = reinterpret_cast<LeafPage *>(sibling);
            if (use_left) {
              donor->MoveLastToFrontOf(leaf);
              parent->SetKeyAt(index, leaf->KeyAt(0));
            } else {
              donor->MoveFirstToEndOf(leaf);
              parent->SetKeyAt(index + 1, donor->KeyAt(0));
            }
          } else {
            auto *node = reinterpret_cast<InternalPage *>(child);
            auto *donor = reinterpret_cast<InternalPage *>(sibling);
            if (use_left) {
              moved_child = donor->ValueAt(donor->GetSize() - 1);
              const KeyType new_separator = donor->KeyAt(donor->GetSize() - 1);
              donor->MoveLastToFrontOf(node, parent->KeyAt(index), nullptr);
              parent->SetKeyAt(index, new_separator);
            } else {
              moved_child = donor->ValueAt(0);
              const KeyType new_separator = donor->KeyAt(1);
              donor->MoveFirstToEndOf(node, parent->KeyAt(index + 1), nullptr);
              parent->SetKeyAt(index + 1, new_separator);
            }
          }
          context.MarkDirty(current_page);
          context.MarkDirty(child_page);
          context.MarkDirty(sibling_page);
          // The structural parent is still protected, so the completed donor
          // may release its pin before fetching a moved child.
          context.ReleasePage(sibling_page);
          if (moved_child != INVALID_PAGE_ID) {
            Page *moved = context.FetchPage(moved_child);
            reinterpret_cast<BPlusTreePage *>(moved->GetData())->SetParentPageId(child_id);
            context.MarkDirty(moved);
            context.ReleasePage(moved);
          }
        } else {
          Page *destination_page = use_left ? sibling_page : child_page;
          Page *source_page = use_left ? child_page : sibling_page;
          auto *destination = reinterpret_cast<BPlusTreePage *>(destination_page->GetData());
          auto *source = reinterpret_cast<BPlusTreePage *>(source_page->GetData());
          const page_id_t destination_id = destination_page->GetPageId();
          const int separator_index = use_left ? index : index + 1;
          std::vector<page_id_t> moved_children;
          if (child->IsLeafPage()) {
            reinterpret_cast<LeafPage *>(source)->MoveAllTo(reinterpret_cast<LeafPage *>(destination));
          } else {
            auto *source_node = reinterpret_cast<InternalPage *>(source);
            for (int i = 0; i < source_node->GetSize(); i++) {
              moved_children.push_back(source_node->ValueAt(i));
            }
            source_node->MoveAllTo(reinterpret_cast<InternalPage *>(destination), parent->KeyAt(separator_index),
                                   nullptr);
          }
          parent->Remove(separator_index);
          context.MarkDirty(current_page);
          context.MarkDirty(destination_page);
          context.RetirePage(source_page);
          context.ReleasePage(source_page);
          for (page_id_t moved_id : moved_children) {
            Page *moved = context.FetchPage(moved_id);
            reinterpret_cast<BPlusTreePage *>(moved->GetData())->SetParentPageId(destination_id);
            context.MarkDirty(moved);
            context.ReleasePage(moved);
          }
          child_page = destination_page;
          child = destination;
          if (parent->IsRootPage() && parent->GetSize() == 1) {
            BUSTUB_ASSERT(context.HoldsRootWrite(), "root contraction needs the root entrance latch");
            child->SetParentPageId(INVALID_PAGE_ID);
            root_page_id_ = destination_id;
            root_changed = true;
            context.RetirePage(current_page);
          }
        }
      }
      context.KeepOnly(child_page, root_changed);
      current_page = child_page;
      current = child;
    }
    if (!retry) {
      auto *leaf = reinterpret_cast<LeafPage *>(current);
      const int size = leaf->GetSize();
      leaf->RemoveAndDeleteRecord(key, comparator_);
      if (leaf->GetSize() != size) {
        context.MarkDirty(current_page);
      }
      if (leaf->IsRootPage() && leaf->GetSize() == 0) {
        root_page_id_ = INVALID_PAGE_ID;
        root_changed = true;
        context.RetirePage(current_page);
      }
    }
    // No more tree latches are acquired after the header. A retry may commit a
    // topology-only preparation, but the key is deleted only in the final leaf.
    if (root_changed) {
      SetRootPageId(root_page_id_, &context);
    }
    if (!retry) {
      return;
    }
  }
}

/*****************************************************************************
 * INDEX ITERATOR
 *****************************************************************************/
/*
 * Input parameter is void, find the leftmost leaf page first, then construct
 * index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE {
  Page *page = FindLeafPageRead(KeyType{}, true);
  if (page == nullptr) {
    return INDEXITERATOR_TYPE();
  }
  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  INDEXITERATOR_TYPE iterator(buffer_pool_manager_, page, 0, true);
  if (leaf->GetSize() == 0) {
    ++iterator;
  }
  return iterator;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE {
  Page *page = FindLeafPageRead(key);
  if (page == nullptr) {
    return INDEXITERATOR_TYPE();
  }
  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  const int index = leaf->KeyIndex(key, comparator_);
  INDEXITERATOR_TYPE iterator(buffer_pool_manager_, page, index, true);
  if (index >= leaf->GetSize()) {
    ++iterator;
  }
  return iterator;
}

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE {
  // 结束态以 page_ 为空表示，不持有任何页面的 pin，因此返回默认构造的迭代器。
  return INDEXITERATOR_TYPE();
}

/**
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t {
  BPlusTreeLatchContext context(buffer_pool_manager_, &latch_state_, BPlusTreeOperation::SEARCH);
  return root_page_id_;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::SetRootPageId(page_id_t page_id, BPlusTreeLatchContext *context, int insert_record) {
  BUSTUB_ASSERT(context->HoldsRootWrite(), "changing root requires the root entrance write latch");
  Page *page = context->FetchPage(HEADER_PAGE_ID);
  auto *header = reinterpret_cast<HeaderPage *>(page->GetData());
  page_id_t recorded_root;
  const bool registered = insert_record != 0 && header->GetRootId(index_name_, &recorded_root);
  const bool updated = insert_record != 0 && !registered ? header->InsertRecord(index_name_, page_id)
                                                         : header->UpdateRecord(index_name_, page_id);
  BUSTUB_ASSERT(updated, "header root record must exist exactly once");
  context->MarkDirty(page);
  root_page_id_ = page_id;
}

/*****************************************************************************
 * UTILITIES AND DEBUG
 *****************************************************************************/
/*
 * Update/Insert root page id in header page(where page_id = 0, header_page is
 * defined under include/page/header_page.h)
 * Call this method everytime root page id is changed.
 * @parameter: insert_record      default value is false. When set to true,
 * insert a record <index_name, root_page_id> into header page instead of
 * updating it.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UpdateRootPageId(int insert_record) {
  Page *page = buffer_pool_manager_->FetchPage(HEADER_PAGE_ID);
  if (page == nullptr) {
    throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree header FetchPage: buffer pool exhausted");
  }
  page->WLatch();
  auto *header_page = reinterpret_cast<HeaderPage *>(page->GetData());
  if (insert_record != 0) {
    // create a new record<index_name + root_page_id> in header_page
    header_page->InsertRecord(index_name_, root_page_id_);
  } else {
    // update root_page_id in header_page
    header_page->UpdateRecord(index_name_, root_page_id_);
  }
  page->WUnlatch();
  buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, true);
}

/*
 * This method is used for test only
 * Read data from file and insert one by one
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::InsertFromFile(const std::string &file_name, Transaction *transaction) {
  int64_t key;
  std::ifstream input(file_name);
  while (input) {
    input >> key;

    KeyType index_key;
    index_key.SetFromInteger(key);
    RID rid(key);
    Insert(index_key, rid, transaction);
  }
}
/*
 * This method is used for test only
 * Read data from file and remove one by one
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::RemoveFromFile(const std::string &file_name, Transaction *transaction) {
  int64_t key;
  std::ifstream input(file_name);
  while (input) {
    input >> key;
    KeyType index_key;
    index_key.SetFromInteger(key);
    Remove(index_key, transaction);
  }
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Draw(BufferPoolManager *bpm, const std::string &outf) {
  if (IsEmpty()) {
    LOG_WARN("Draw an empty tree");
    return;
  }
  std::ofstream out(outf);
  out << "digraph G {" << std::endl;
  ToGraph(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_page_id_)->GetData()), bpm, out);
  out << "}" << std::endl;
  out.flush();
  out.close();
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Print(BufferPoolManager *bpm) {
  if (IsEmpty()) {
    LOG_WARN("Print an empty tree");
    return;
  }
  ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_page_id_)->GetData()), bpm);
}

/**
 * This method is used for debug only, You don't need to modify
 * @tparam KeyType
 * @tparam ValueType
 * @tparam KeyComparator
 * @param page
 * @param bpm
 * @param out
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ToGraph(BPlusTreePage *page, BufferPoolManager *bpm, std::ofstream &out) const {
  std::string leaf_prefix("LEAF_");
  std::string internal_prefix("INT_");
  if (page->IsLeafPage()) {
    auto *leaf = reinterpret_cast<LeafPage *>(page);
    // Print node name
    out << leaf_prefix << leaf->GetPageId();
    // Print node properties
    out << "[shape=plain color=green ";
    // Print data of the node
    out << "label=<<TABLE BORDER=\"0\" CELLBORDER=\"1\" CELLSPACING=\"0\" CELLPADDING=\"4\">\n";
    // Print data
    out << "<TR><TD COLSPAN=\"" << leaf->GetSize() << "\">P=" << leaf->GetPageId() << "</TD></TR>\n";
    out << "<TR><TD COLSPAN=\"" << leaf->GetSize() << "\">"
        << "max_size=" << leaf->GetMaxSize() << ",min_size=" << leaf->GetMinSize() << ",size=" << leaf->GetSize()
        << "</TD></TR>\n";
    out << "<TR>";
    for (int i = 0; i < leaf->GetSize(); i++) {
      out << "<TD>" << leaf->KeyAt(i) << "</TD>\n";
    }
    out << "</TR>";
    // Print table end
    out << "</TABLE>>];\n";
    // Print Leaf node link if there is a next page
    if (leaf->GetNextPageId() != INVALID_PAGE_ID) {
      out << leaf_prefix << leaf->GetPageId() << " -> " << leaf_prefix << leaf->GetNextPageId() << ";\n";
      out << "{rank=same " << leaf_prefix << leaf->GetPageId() << " " << leaf_prefix << leaf->GetNextPageId() << "};\n";
    }

    // Print parent links if there is a parent
    if (leaf->GetParentPageId() != INVALID_PAGE_ID) {
      out << internal_prefix << leaf->GetParentPageId() << ":p" << leaf->GetPageId() << " -> " << leaf_prefix
          << leaf->GetPageId() << ";\n";
    }
  } else {
    auto *inner = reinterpret_cast<InternalPage *>(page);
    // Print node name
    out << internal_prefix << inner->GetPageId();
    // Print node properties
    out << "[shape=plain color=pink ";  // why not?
    // Print data of the node
    out << "label=<<TABLE BORDER=\"0\" CELLBORDER=\"1\" CELLSPACING=\"0\" CELLPADDING=\"4\">\n";
    // Print data
    out << "<TR><TD COLSPAN=\"" << inner->GetSize() << "\">P=" << inner->GetPageId() << "</TD></TR>\n";
    out << "<TR><TD COLSPAN=\"" << inner->GetSize() << "\">"
        << "max_size=" << inner->GetMaxSize() << ",min_size=" << inner->GetMinSize() << ",size=" << inner->GetSize()
        << "</TD></TR>\n";
    out << "<TR>";
    for (int i = 0; i < inner->GetSize(); i++) {
      out << "<TD PORT=\"p" << inner->ValueAt(i) << "\">";
      if (i > 0) {
        out << inner->KeyAt(i);
      } else {
        out << " ";
      }
      out << "</TD>\n";
    }
    out << "</TR>";
    // Print table end
    out << "</TABLE>>];\n";
    // Print Parent link
    if (inner->GetParentPageId() != INVALID_PAGE_ID) {
      out << internal_prefix << inner->GetParentPageId() << ":p" << inner->GetPageId() << " -> " << internal_prefix
          << inner->GetPageId() << ";\n";
    }
    // Print leaves
    for (int i = 0; i < inner->GetSize(); i++) {
      auto child_page = reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(inner->ValueAt(i))->GetData());
      ToGraph(child_page, bpm, out);
      if (i > 0) {
        auto sibling_page = reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(inner->ValueAt(i - 1))->GetData());
        if (!sibling_page->IsLeafPage() && !child_page->IsLeafPage()) {
          out << "{rank=same " << internal_prefix << sibling_page->GetPageId() << " " << internal_prefix
              << child_page->GetPageId() << "};\n";
        }
        bpm->UnpinPage(sibling_page->GetPageId(), false);
      }
    }
  }
  bpm->UnpinPage(page->GetPageId(), false);
}

/**
 * This function is for debug only, you don't need to modify
 * @tparam KeyType
 * @tparam ValueType
 * @tparam KeyComparator
 * @param page
 * @param bpm
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ToString(BPlusTreePage *page, BufferPoolManager *bpm) const {
  if (page->IsLeafPage()) {
    auto *leaf = reinterpret_cast<LeafPage *>(page);
    std::cout << "Leaf Page: " << leaf->GetPageId() << " parent: " << leaf->GetParentPageId()
              << " next: " << leaf->GetNextPageId() << std::endl;
    for (int i = 0; i < leaf->GetSize(); i++) {
      std::cout << leaf->KeyAt(i) << ",";
    }
    std::cout << std::endl;
    std::cout << std::endl;
  } else {
    auto *internal = reinterpret_cast<InternalPage *>(page);
    std::cout << "Internal Page: " << internal->GetPageId() << " parent: " << internal->GetParentPageId() << std::endl;
    for (int i = 0; i < internal->GetSize(); i++) {
      std::cout << internal->KeyAt(i) << ": " << internal->ValueAt(i) << ",";
    }
    std::cout << std::endl;
    std::cout << std::endl;
    for (int i = 0; i < internal->GetSize(); i++) {
      ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(internal->ValueAt(i))->GetData()), bpm);
    }
  }
  bpm->UnpinPage(page->GetPageId(), false);
}

template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;
template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;
template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;
template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;
template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
