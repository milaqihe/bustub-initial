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
  latch_state_.root_latch_.RLock();
  const bool empty = root_page_id_ == INVALID_PAGE_ID;
  latch_state_.root_latch_.RUnlock();
  return empty;
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPage(const KeyType &key, bool leftmost) -> Page * {
  if (root_page_id_ == INVALID_PAGE_ID) {
    return nullptr;
  }
  Page *page = buffer_pool_manager_->FetchPage(root_page_id_);
  if (page == nullptr) {
    throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree FetchPage: buffer pool exhausted");
  }
  auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto *inner = reinterpret_cast<InternalPage *>(node);
    page_id_t child_page_id = leftmost ? inner->ValueAt(0) : inner->Lookup(key, comparator_);
    Page *child_page = buffer_pool_manager_->FetchPage(child_page_id);
    buffer_pool_manager_->UnpinPage(node->GetPageId(), false);
    if (child_page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree child FetchPage: buffer pool exhausted");
    }
    page = child_page;
    node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  }
  return page;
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
  if (IsEmpty()) {
    page_id_t page_id;
    Page *page = buffer_pool_manager_->NewPage(&page_id);
    if (page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree NewPage: buffer pool exhausted");
    }
    auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
    leaf->Init(page_id, INVALID_PAGE_ID, leaf_max_size_);
    leaf->Insert(key, value, comparator_);
    root_page_id_ = page_id;
    UpdateRootPageId(1);
    buffer_pool_manager_->UnpinPage(page_id, true);
    return true;
  }

  Page *page = FindLeafPage(key);
  if (page == nullptr) {
    return false;
  }
  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());

  ValueType existing_value;
  if (leaf->Lookup(key, &existing_value, comparator_)) {
    buffer_pool_manager_->UnpinPage(leaf->GetPageId(), false);
    return false;
  }

  if (leaf->GetSize() >= leaf->GetMaxSize()) {
    page_id_t new_leaf_page_id;
    Page *new_page = buffer_pool_manager_->NewPage(&new_leaf_page_id);
    if (new_page == nullptr) {
      buffer_pool_manager_->UnpinPage(leaf->GetPageId(), false);
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree split NewPage: buffer pool exhausted");
    }
    auto *new_leaf = reinterpret_cast<LeafPage *>(new_page->GetData());
    new_leaf->Init(new_leaf_page_id, leaf->GetParentPageId(), leaf_max_size_);
    leaf->MoveHalfTo(new_leaf, buffer_pool_manager_);
    const KeyType middle_key = new_leaf->KeyAt(0);
    if (comparator_(key, middle_key) < 0) {
      leaf->Insert(key, value, comparator_);
    } else {
      new_leaf->Insert(key, value, comparator_);
    }
    page_id_t parent_page_id = leaf->GetParentPageId();
    page_id_t leaf_page_id = leaf->GetPageId();
    buffer_pool_manager_->UnpinPage(new_leaf_page_id, true);
    buffer_pool_manager_->UnpinPage(leaf_page_id, true);
    InsertIntoParent(parent_page_id, leaf_page_id, middle_key, new_leaf_page_id);
    return true;
  }

  leaf->Insert(key, value, comparator_);
  buffer_pool_manager_->UnpinPage(leaf->GetPageId(), true);
  return true;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::InsertIntoParent(page_id_t parent_page_id, page_id_t old_page_id, const KeyType &key,
                                      page_id_t new_page_id) {
  if (parent_page_id == INVALID_PAGE_ID) {
    page_id_t new_root_page_id;
    Page *page = buffer_pool_manager_->NewPage(&new_root_page_id);
    if (page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree root NewPage: buffer pool exhausted");
    }
    auto *root = reinterpret_cast<InternalPage *>(page->GetData());
    root->Init(new_root_page_id, INVALID_PAGE_ID, internal_max_size_);
    root->PopulateNewRoot(old_page_id, key, new_page_id);
    root_page_id_ = new_root_page_id;
    buffer_pool_manager_->UnpinPage(new_root_page_id, true);
    UpdateRootPageId(0);
    SetChildParent(old_page_id, new_root_page_id);
    SetChildParent(new_page_id, new_root_page_id);
    return;
  }

  Page *page = buffer_pool_manager_->FetchPage(parent_page_id);
  if (page == nullptr) {
    throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree parent FetchPage: buffer pool exhausted");
  }
  auto *parent = reinterpret_cast<InternalPage *>(page->GetData());
  page_id_t grandparent_page_id = parent->GetParentPageId();

  if (parent->GetSize() >= parent->GetMaxSize()) {
    const int split_index = parent->GetSize() / 2;
    const KeyType up_key = parent->KeyAt(split_index);

    page_id_t new_internal_page_id;
    Page *new_page = buffer_pool_manager_->NewPage(&new_internal_page_id);
    if (new_page == nullptr) {
      buffer_pool_manager_->UnpinPage(parent_page_id, false);
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree internal NewPage: buffer pool exhausted");
    }
    auto *new_internal = reinterpret_cast<InternalPage *>(new_page->GetData());
    new_internal->Init(new_internal_page_id, grandparent_page_id, internal_max_size_);
    // Repair child metadata after releasing both internal-page pins. With the
    // header pinned, a three-frame pool has no frame left for children here.
    parent->MoveHalfTo(new_internal, nullptr);

    page_id_t target_page_id = parent_page_id;
    if (new_internal->ValueIndex(old_page_id) >= 0) {
      new_internal->InsertNodeAfter(old_page_id, key, new_page_id);
      target_page_id = new_internal_page_id;
    } else {
      parent->InsertNodeAfter(old_page_id, key, new_page_id);
    }

    std::vector<page_id_t> moved_children;
    for (int i = 0; i < new_internal->GetSize(); i++) {
      moved_children.push_back(new_internal->ValueAt(i));
    }
    buffer_pool_manager_->UnpinPage(new_internal_page_id, true);
    buffer_pool_manager_->UnpinPage(parent_page_id, true);

    for (page_id_t child : moved_children) {
      SetChildParent(child, new_internal_page_id);
    }
    if (target_page_id == parent_page_id) {
      SetChildParent(new_page_id, parent_page_id);
    }
    InsertIntoParent(grandparent_page_id, parent_page_id, up_key, new_internal_page_id);
    return;
  }

  parent->InsertNodeAfter(old_page_id, key, new_page_id);
  buffer_pool_manager_->UnpinPage(parent_page_id, true);
  SetChildParent(new_page_id, parent_page_id);
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::SetChildParent(page_id_t child_page_id, page_id_t parent_page_id) {
  Page *page = buffer_pool_manager_->FetchPage(child_page_id);
  if (page == nullptr) {
    throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree parent repair FetchPage: buffer pool exhausted");
  }
  reinterpret_cast<BPlusTreePage *>(page->GetData())->SetParentPageId(parent_page_id);
  buffer_pool_manager_->UnpinPage(child_page_id, true);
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
void BPLUSTREE_TYPE::Remove(const KeyType &key, Transaction *transaction) {}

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
  Page *page = FindLeafPage(KeyType{}, true);
  while (page != nullptr) {
    auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
    if (leaf->GetSize() != 0) {
      return INDEXITERATOR_TYPE(buffer_pool_manager_, page, 0);
    }
    const page_id_t next = leaf->GetNextPageId();
    buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
    if (next == INVALID_PAGE_ID) {
      return INDEXITERATOR_TYPE();
    }
    page = buffer_pool_manager_->FetchPage(next);
    if (page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree scan FetchPage: buffer pool exhausted");
    }
  }
  return INDEXITERATOR_TYPE();
}

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE {
  Page *page = FindLeafPage(key);
  while (page != nullptr) {
    auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
    const int index = leaf->KeyIndex(key, comparator_);
    if (index < leaf->GetSize()) {
      return INDEXITERATOR_TYPE(buffer_pool_manager_, page, index);
    }
    const page_id_t next = leaf->GetNextPageId();
    buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
    if (next == INVALID_PAGE_ID) {
      return INDEXITERATOR_TYPE();
    }
    page = buffer_pool_manager_->FetchPage(next);
    if (page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY, "B+ tree scan FetchPage: buffer pool exhausted");
    }
  }
  return INDEXITERATOR_TYPE();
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
  latch_state_.root_latch_.RLock();
  const page_id_t root = root_page_id_;
  latch_state_.root_latch_.RUnlock();
  return root;
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::SetRootPageId(page_id_t page_id, BPlusTreeLatchContext *context, int insert_record) {
  BUSTUB_ASSERT(context->HoldsRootWrite(), "changing root requires the root entrance write latch");
  root_page_id_ = page_id;
  UpdateRootPageId(insert_record);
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
