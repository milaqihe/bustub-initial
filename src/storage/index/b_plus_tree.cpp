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
auto BPLUSTREE_TYPE::IsEmpty() const -> bool { return root_page_id_ == INVALID_PAGE_ID; }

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
  if (IsEmpty()) {
    return false;
  }
  Page *page = FindLeafPage(key);
  if (page == nullptr) {
    return false;
  }
  auto *leaf = reinterpret_cast<LeafPage *>(page->GetData());
  ValueType value;
  bool found = leaf->Lookup(key, &value, comparator_);
  buffer_pool_manager_->UnpinPage(leaf->GetPageId(), false);
  if (!found) {
    return false;
  }
  result->push_back(value);
  return true;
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
void BPLUSTREE_TYPE::Remove(const KeyType &key, Transaction *transaction) {
  (void)transaction;

  if (IsEmpty()) {
    return;
  }

  // 更新祖先节点中的分隔键。
  // 如果 child 是父节点的第一个孩子，则继续向上寻找。
  auto update_ancestor_min = [&](page_id_t child_id, page_id_t parent_id,
                                 const KeyType &min_key) {
    while (parent_id != INVALID_PAGE_ID) {
      Page *page = buffer_pool_manager_->FetchPage(parent_id);
      if (page == nullptr) {
        throw Exception(ExceptionType::OUT_OF_MEMORY,
                        "B+ tree delete: fetch ancestor failed");
      }

      auto *parent = reinterpret_cast<InternalPage *>(page->GetData());
      int index = parent->ValueIndex(child_id);
      page_id_t next_parent_id = parent->GetParentPageId();

      if (index < 0) {
        buffer_pool_manager_->UnpinPage(parent_id, false);
        throw Exception(ExceptionType::OUT_OF_MEMORY,
                        "B+ tree delete: child not found in parent");
      }

      if (index > 0) {
        parent->SetKeyAt(index, min_key);
        buffer_pool_manager_->UnpinPage(parent_id, true);
        return;
      }

      buffer_pool_manager_->UnpinPage(parent_id, false);
      child_id = parent_id;
      parent_id = next_parent_id;
    }
  };

  // 1. 定位目标叶子节点
  Page *leaf_page = FindLeafPage(key);
  if (leaf_page == nullptr) {
    return;
  }

  auto *leaf = reinterpret_cast<LeafPage *>(leaf_page->GetData());

  ValueType value;
  if (!leaf->Lookup(key, &value, comparator_)) {
    buffer_pool_manager_->UnpinPage(leaf->GetPageId(), false);
    return;
  }

  page_id_t leaf_id = leaf->GetPageId();

  // 2. 删除根叶子节点中的元素
  if (leaf->IsRootPage()) {
    leaf->RemoveAndDeleteRecord(key, comparator_);

    if (leaf->GetSize() == 0) {
      root_page_id_ = INVALID_PAGE_ID;
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      UpdateRootPageId(0);
      buffer_pool_manager_->DeletePage(leaf_id);
    } else {
      buffer_pool_manager_->UnpinPage(leaf_id, true);
    }
    return;
  }

  page_id_t parent_id = leaf->GetParentPageId();

  // 3. 记录删除前的最小键
  KeyType old_min = leaf->KeyAt(0);
  bool remove_first = comparator_(key, old_min) == 0;

  // 4. 删除记录
  leaf->RemoveAndDeleteRecord(key, comparator_);

  bool min_changed = false;
  KeyType new_min{};

  if (remove_first && leaf->GetSize() > 0) {
    new_min = leaf->KeyAt(0);
    min_changed = comparator_(old_min, new_min) != 0;
  }

  // 5. 如果删除后仍满足最小占用要求
  if (leaf->GetSize() >= leaf->GetMinSize()) {
    buffer_pool_manager_->UnpinPage(leaf_id, true);

    if (min_changed) {
      update_ancestor_min(leaf_id, parent_id, new_min);
    }
    return;
  }

  // 6. 获取父节点
  Page *parent_page = buffer_pool_manager_->FetchPage(parent_id);
  if (parent_page == nullptr) {
    buffer_pool_manager_->UnpinPage(leaf_id, true);
    throw Exception(ExceptionType::OUT_OF_MEMORY,
                    "B+ tree delete: fetch parent failed");
  }

  auto *parent = reinterpret_cast<InternalPage *>(parent_page->GetData());

  int index = parent->ValueIndex(leaf_id);
  page_id_t parent_parent_id = parent->GetParentPageId();

  if (index < 0) {
    buffer_pool_manager_->UnpinPage(parent_id, false);
    buffer_pool_manager_->UnpinPage(leaf_id, true);
    return;
  }

  // 7. 尝试从左兄弟借元素
  if (index > 0) {
    page_id_t left_id = parent->ValueAt(index - 1);
    Page *left_page = buffer_pool_manager_->FetchPage(left_id);

    if (left_page == nullptr) {
      buffer_pool_manager_->UnpinPage(parent_id, false);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      throw Exception(ExceptionType::OUT_OF_MEMORY,
                      "B+ tree delete: fetch left sibling failed");
    }

    auto *left = reinterpret_cast<LeafPage *>(left_page->GetData());

    if (left->GetSize() > left->GetMinSize()) {
      left->MoveLastToFrontOf(leaf);
      parent->SetKeyAt(index, leaf->KeyAt(0));

      buffer_pool_manager_->UnpinPage(left_id, true);
      buffer_pool_manager_->UnpinPage(parent_id, true);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      return;
    }

    buffer_pool_manager_->UnpinPage(left_id, false);
  }

  // 8. 尝试从右兄弟借元素
  if (index + 1 < parent->GetSize()) {
    page_id_t right_id = parent->ValueAt(index + 1);
    Page *right_page = buffer_pool_manager_->FetchPage(right_id);

    if (right_page == nullptr) {
      buffer_pool_manager_->UnpinPage(parent_id, false);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      throw Exception(ExceptionType::OUT_OF_MEMORY,
                      "B+ tree delete: fetch right sibling failed");
    }

    auto *right = reinterpret_cast<LeafPage *>(right_page->GetData());

    if (right->GetSize() > right->GetMinSize()) {
      right->MoveFirstToEndOf(leaf);
      parent->SetKeyAt(index + 1, right->KeyAt(0));

      KeyType current_min = leaf->KeyAt(0);

      buffer_pool_manager_->UnpinPage(right_id, true);
      buffer_pool_manager_->UnpinPage(parent_id, true);
      buffer_pool_manager_->UnpinPage(leaf_id, true);

      if (index == 0) {
        update_ancestor_min(parent_id, parent_parent_id, current_min);
      }
      return;
    }

    buffer_pool_manager_->UnpinPage(right_id, false);
  }

  // 9. 左右兄弟都不能借元素，执行合并
  bool merged_into_right = false;
  KeyType merged_min{};

  if (index > 0) {
    // 当前叶子合并到左兄弟
    page_id_t left_id = parent->ValueAt(index - 1);
    Page *left_page = buffer_pool_manager_->FetchPage(left_id);

    if (left_page == nullptr) {
      buffer_pool_manager_->UnpinPage(parent_id, false);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      throw Exception(ExceptionType::OUT_OF_MEMORY,
                      "B+ tree delete: fetch merge-left page failed");
    }

    auto *left = reinterpret_cast<LeafPage *>(left_page->GetData());

    leaf->MoveAllTo(left);
    parent->Remove(index);

    buffer_pool_manager_->UnpinPage(left_id, true);
    buffer_pool_manager_->UnpinPage(parent_id, true);
    buffer_pool_manager_->UnpinPage(leaf_id, true);

    buffer_pool_manager_->DeletePage(leaf_id);

  } else if (index + 1 < parent->GetSize()) {
    // 右兄弟合并到当前叶子
    page_id_t right_id = parent->ValueAt(index + 1);
    Page *right_page = buffer_pool_manager_->FetchPage(right_id);

    if (right_page == nullptr) {
      buffer_pool_manager_->UnpinPage(parent_id, false);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      throw Exception(ExceptionType::OUT_OF_MEMORY,
                      "B+ tree delete: fetch merge-right page failed");
    }

    auto *right = reinterpret_cast<LeafPage *>(right_page->GetData());

    right->MoveAllTo(leaf);
    parent->Remove(index + 1);

    merged_min = leaf->KeyAt(0);
    merged_into_right = true;

    buffer_pool_manager_->UnpinPage(right_id, true);
    buffer_pool_manager_->UnpinPage(parent_id, true);
    buffer_pool_manager_->UnpinPage(leaf_id, true);

    buffer_pool_manager_->DeletePage(right_id);

  } else {
    // The parent has only this child, so there is no same-parent leaf sibling.
    // First collapse a one-child root. A non-empty leaf must be kept: removing
    // it here would lose the remaining records. If it becomes empty, remove
    // it and propagate the empty internal page upward.
    if (parent->IsRootPage()) {
      const bool leaf_is_empty = leaf->GetSize() == 0;
      parent->Remove(index);
      root_page_id_ = leaf_is_empty ? INVALID_PAGE_ID : leaf_id;
      if (!leaf_is_empty) {
        leaf->SetParentPageId(INVALID_PAGE_ID);
      }
      buffer_pool_manager_->UnpinPage(parent_id, true);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      UpdateRootPageId(0);
      buffer_pool_manager_->DeletePage(parent_id);
      if (leaf_is_empty) {
        buffer_pool_manager_->DeletePage(leaf_id);
      }
      return;
    }

    if (leaf->GetSize() == 0) {
      parent->Remove(index);
      buffer_pool_manager_->UnpinPage(parent_id, true);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      buffer_pool_manager_->DeletePage(leaf_id);
    } else {
      const KeyType current_min = leaf->KeyAt(0);
      buffer_pool_manager_->UnpinPage(parent_id, false);
      buffer_pool_manager_->UnpinPage(leaf_id, true);
      if (min_changed) {
        update_ancestor_min(parent_id, parent_parent_id, current_min);
      }
      return;
    }
  }

  // 当前叶子是父节点第一个孩子时，更新祖先的最小键。
  if (merged_into_right) {
    update_ancestor_min(parent_id, parent_parent_id, merged_min);
  }

  // 10. 从父节点开始向上处理内部节点下溢
  page_id_t current_id = parent_id;

  while (current_id != INVALID_PAGE_ID) {
    Page *current_page = buffer_pool_manager_->FetchPage(current_id);

    if (current_page == nullptr) {
      throw Exception(ExceptionType::OUT_OF_MEMORY,
                      "B+ tree delete: fetch internal page failed");
    }

    auto *current = reinterpret_cast<InternalPage *>(current_page->GetData());

    // 11. 根节点收缩
    if (current->IsRootPage()) {
      if (current->GetSize() == 1) {
        page_id_t child_id = current->RemoveAndReturnOnlyChild();
        root_page_id_ = child_id;
        buffer_pool_manager_->UnpinPage(current_id, true);

        Page *child_page = buffer_pool_manager_->FetchPage(child_id);
        if (child_page == nullptr) {
          throw Exception(ExceptionType::OUT_OF_MEMORY,
                          "B+ tree delete: fetch new root failed");
        }

        auto *child = reinterpret_cast<BPlusTreePage *>(child_page->GetData());
        child->SetParentPageId(INVALID_PAGE_ID);
        const bool child_is_leaf = child->IsLeafPage();
        const int child_size = child->GetSize();
        const bool child_is_empty = child_size == 0;
        const bool child_is_unary_internal = !child_is_leaf && child_size == 1;

        if (child_is_empty) {
          root_page_id_ = INVALID_PAGE_ID;
        }
        buffer_pool_manager_->UnpinPage(child_id, true);

        UpdateRootPageId(0);
        buffer_pool_manager_->DeletePage(current_id);
        if (child_is_empty) {
          buffer_pool_manager_->DeletePage(child_id);
          return;
        }
        if (child_is_unary_internal) {
          // Continue shrinking: the new root may itself have only one child.
          current_id = child_id;
          continue;
        }
        return;

      } else if (current->GetSize() == 0) {
        root_page_id_ = INVALID_PAGE_ID;

        buffer_pool_manager_->UnpinPage(current_id, true);
        UpdateRootPageId(0);
        buffer_pool_manager_->DeletePage(current_id);

      } else {
        buffer_pool_manager_->UnpinPage(current_id, false);
      }

      return;
    }

    // 12. 当前内部节点没有下溢
    if (current->GetSize() >= current->GetMinSize()) {
      buffer_pool_manager_->UnpinPage(current_id, false);
      return;
    }

    // 13. 获取祖父节点
    page_id_t grandparent_id = current->GetParentPageId();

    Page *grandparent_page = buffer_pool_manager_->FetchPage(grandparent_id);
    if (grandparent_page == nullptr) {
      buffer_pool_manager_->UnpinPage(current_id, false);
      throw Exception(ExceptionType::OUT_OF_MEMORY,
                      "B+ tree delete: fetch grandparent failed");
    }

    auto *grandparent =
        reinterpret_cast<InternalPage *>(grandparent_page->GetData());

    int current_index = grandparent->ValueIndex(current_id);

    if (current_index < 0) {
      buffer_pool_manager_->UnpinPage(grandparent_id, false);
      buffer_pool_manager_->UnpinPage(current_id, false);
      return;
    }

    // 14. 尝试从左兄弟借一个孩子
    if (current_index > 0) {
      page_id_t left_id = grandparent->ValueAt(current_index - 1);
      Page *left_page = buffer_pool_manager_->FetchPage(left_id);

      if (left_page == nullptr) {
        buffer_pool_manager_->UnpinPage(grandparent_id, false);
        buffer_pool_manager_->UnpinPage(current_id, false);
        throw Exception(ExceptionType::OUT_OF_MEMORY,
                        "B+ tree delete: fetch internal left sibling failed");
      }

      auto *left = reinterpret_cast<InternalPage *>(left_page->GetData());

      if (left->GetSize() > left->GetMinSize()) {
        page_id_t moved_child = left->ValueAt(left->GetSize() - 1);
        KeyType new_separator = left->KeyAt(left->GetSize() - 1);

        left->MoveLastToFrontOf(
            current, grandparent->KeyAt(current_index), nullptr);

        grandparent->SetKeyAt(current_index, new_separator);

        buffer_pool_manager_->UnpinPage(left_id, true);
        buffer_pool_manager_->UnpinPage(grandparent_id, true);
        buffer_pool_manager_->UnpinPage(current_id, true);

        SetChildParent(moved_child, current_id);
        return;
      }

      buffer_pool_manager_->UnpinPage(left_id, false);
    }

    // 15. 尝试从右兄弟借一个孩子
    if (current_index + 1 < grandparent->GetSize()) {
      page_id_t right_id = grandparent->ValueAt(current_index + 1);
      Page *right_page = buffer_pool_manager_->FetchPage(right_id);

      if (right_page == nullptr) {
        buffer_pool_manager_->UnpinPage(grandparent_id, false);
        buffer_pool_manager_->UnpinPage(current_id, false);
        throw Exception(ExceptionType::OUT_OF_MEMORY,
                        "B+ tree delete: fetch internal right sibling failed");
      }

      auto *right = reinterpret_cast<InternalPage *>(right_page->GetData());


      if (right->GetSize() > right->GetMinSize()) {
        page_id_t moved_child = right->ValueAt(0);
        KeyType new_separator = right->KeyAt(1);

        right->MoveFirstToEndOf(
            current, grandparent->KeyAt(current_index + 1), nullptr);

        // 使用移动前保存的正确分隔键
        grandparent->SetKeyAt(current_index + 1, new_separator);

        buffer_pool_manager_->UnpinPage(right_id, true);
        buffer_pool_manager_->UnpinPage(grandparent_id, true);
        buffer_pool_manager_->UnpinPage(current_id, true);

        SetChildParent(moved_child, current_id);
        return;
      }


      buffer_pool_manager_->UnpinPage(right_id, false);
    }

    // 16. 无法借元素，向左合并
    if (current_index > 0) {
      page_id_t left_id = grandparent->ValueAt(current_index - 1);
      Page *left_page = buffer_pool_manager_->FetchPage(left_id);

      if (left_page == nullptr) {
        buffer_pool_manager_->UnpinPage(grandparent_id, false);
        buffer_pool_manager_->UnpinPage(current_id, false);
        throw Exception(ExceptionType::OUT_OF_MEMORY,
                        "B+ tree delete: fetch internal merge-left failed");
      }

      auto *left = reinterpret_cast<InternalPage *>(left_page->GetData());

      std::vector<page_id_t> moved_children;
      for (int i = 0; i < current->GetSize(); i++) {
        moved_children.push_back(current->ValueAt(i));
      }

      current->MoveAllTo(
          left, grandparent->KeyAt(current_index), nullptr);

      grandparent->Remove(current_index);

      buffer_pool_manager_->UnpinPage(left_id, true);
      buffer_pool_manager_->UnpinPage(grandparent_id, true);
      buffer_pool_manager_->UnpinPage(current_id, true);

      buffer_pool_manager_->DeletePage(current_id);

      for (page_id_t child_id : moved_children) {
        SetChildParent(child_id, left_id);
      }

      current_id = grandparent_id;
      continue;
    }

    // 17. 没有左兄弟时，向右合并
    if (current_index + 1 < grandparent->GetSize()) {
      page_id_t right_id = grandparent->ValueAt(current_index + 1);
      Page *right_page = buffer_pool_manager_->FetchPage(right_id);

      if (right_page == nullptr) {
        buffer_pool_manager_->UnpinPage(grandparent_id, false);
        buffer_pool_manager_->UnpinPage(current_id, false);
        throw Exception(ExceptionType::OUT_OF_MEMORY,
                        "B+ tree delete: fetch internal merge-right failed");
      }

      auto *right = reinterpret_cast<InternalPage *>(right_page->GetData());

      std::vector<page_id_t> moved_children;
      for (int i = 0; i < right->GetSize(); i++) {
        moved_children.push_back(right->ValueAt(i));
      }

      right->MoveAllTo(
          current, grandparent->KeyAt(current_index + 1), nullptr);

      grandparent->Remove(current_index + 1);

      buffer_pool_manager_->UnpinPage(right_id, true);
      buffer_pool_manager_->UnpinPage(grandparent_id, true);
      buffer_pool_manager_->UnpinPage(current_id, true);

      buffer_pool_manager_->DeletePage(right_id);

      for (page_id_t child_id : moved_children) {
        SetChildParent(child_id, current_id);
      }

      current_id = grandparent_id;
      continue;
    }

    // No sibling exists at this level. This can happen when a one-child
    // internal page loses its only child. Remove the empty page from its
    // parent and continue upward so the parent can be shrunk or rebalanced.
    if (current->GetSize() == 0) {
      grandparent->Remove(current_index);
      buffer_pool_manager_->UnpinPage(grandparent_id, true);
      buffer_pool_manager_->UnpinPage(current_id, true);
      buffer_pool_manager_->DeletePage(current_id);
      current_id = grandparent_id;
      continue;
    }

    buffer_pool_manager_->UnpinPage(grandparent_id, false);
    buffer_pool_manager_->UnpinPage(current_id, false);
    return;
  }
}

INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/**
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t { return root_page_id_; }

/*****************************************************************************
 * UTILITIES AND DEBUG
 *****************************************************************************/
/*
 * Update/Insert root page id in header page(where page_id = 0, header_page is
 * defined under include/page/header_page.h)
 * Call this method everytime root page id is changed.
 * @parameter: insert_record      default value is false. When set to true,
 * try to insert a new record; if the index name already exists, update its
 * root page id instead.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UpdateRootPageId(int insert_record) {
  auto *header_page = static_cast<HeaderPage *>(buffer_pool_manager_->FetchPage(HEADER_PAGE_ID));
  if (insert_record != 0) {
    // A tree can become empty and later be populated again. In that case its
    // header record already exists, so fall back to updating it.
    if (!header_page->InsertRecord(index_name_, root_page_id_)) {
      header_page->UpdateRecord(index_name_, root_page_id_);
    }
  } else if (!header_page->UpdateRecord(index_name_, root_page_id_) && root_page_id_ != INVALID_PAGE_ID) {
    // Keep the helper robust if a valid root is installed before its record
    // has been created.
    header_page->InsertRecord(index_name_, root_page_id_);
  }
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
