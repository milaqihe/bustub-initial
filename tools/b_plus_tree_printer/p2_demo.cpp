#include <algorithm>
#include <fstream>
#include <iostream>
#include <queue>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "buffer/buffer_pool_manager_instance.h"
#include "storage/disk/disk_manager_memory.h"
#include "storage/index/b_plus_tree.h"
#include "test_util.h"  // NOLINT

namespace bustub {
namespace {
using Key = GenericKey<8>;
using Comparator = GenericComparator<8>;
using Tree = BPlusTree<Key, RID, Comparator>;
using Leaf = BPlusTreeLeafPage<Key, RID, Comparator>;
using Internal = BPlusTreeInternalPage<Key, page_id_t, Comparator>;

auto MakeKey(int64_t value) -> Key {
  Key key;
  key.SetFromInteger(value);
  return key;
}

template <typename T>
void WriteArray(std::ostream &out, const std::vector<T> &items) {
  out << '[';
  for (size_t i = 0; i < items.size(); ++i) {
    if (i != 0) {
      out << ',';
    }
    out << items[i];
  }
  out << ']';
}

void Snapshot(std::ostream &out, Tree *tree, BufferPoolManagerInstance *bpm, const std::set<int64_t> &expected,
              const std::string &action, int64_t operand, bool first) {
  std::vector<int64_t> scan;
  for (auto it = tree->Begin(); it != tree->End(); ++it) {
    scan.push_back((*it).first.ToString());
  }
  BUSTUB_ENSURE(scan == std::vector<int64_t>(expected.begin(), expected.end()),
                "demo scan differs from independent set");
  std::vector<int64_t> seek;
  for (auto it = tree->Begin(MakeKey(35)); it != tree->End(); ++it) {
    seek.push_back((*it).first.ToString());
  }
  BUSTUB_ENSURE(seek == std::vector<int64_t>(expected.lower_bound(35), expected.end()), "demo seek differs from set");
  std::vector<RID> found;
  const bool has_30 = tree->GetValue(MakeKey(30), &found);
  BUSTUB_ENSURE(has_30 == (expected.count(30) != 0), "demo point lookup differs from set");
  BUSTUB_ENSURE(!has_30 || (found.size() == 1 && found[0] == RID(30)), "demo duplicate changed the stored RID");
  const page_id_t root = tree->GetRootPageId();
  out << (first ? "" : ",\n") << "{\"action\":\"" << action << "\",\"operand\":" << operand << ",\"root\":" << root
      << ",\"scan\":";
  WriteArray(out, scan);
  out << ",\"seek35\":";
  WriteArray(out, seek);
  out << ",\"found30\":" << (has_30 ? "true" : "false") << ",\"nodes\":[";
  std::queue<std::pair<page_id_t, int>> pending;
  if (root != INVALID_PAGE_ID) {
    pending.emplace(root, 1);
  }
  bool first_node = true;
  int height = 0;
  int leaves = 0;
  while (!pending.empty()) {
    auto [id, depth] = pending.front();
    pending.pop();
    height = std::max(height, depth);
    Page *page = bpm->FetchPage(id);
    BUSTUB_ENSURE(page != nullptr, "demo cannot fetch tree node");
    auto *node = reinterpret_cast<BPlusTreePage *>(page->GetData());
    out << (first_node ? "" : ",") << "{\"id\":" << id << ",\"parent\":" << node->GetParentPageId()
        << ",\"leaf\":" << (node->IsLeafPage() ? "true" : "false") << ",\"size\":" << node->GetSize() << ",\"keys\":";
    first_node = false;
    std::vector<int64_t> keys;
    std::vector<page_id_t> children;
    page_id_t next = INVALID_PAGE_ID;
    if (node->IsLeafPage()) {
      ++leaves;
      auto *leaf = reinterpret_cast<Leaf *>(node);
      for (int i = 0; i < leaf->GetSize(); ++i) {
        keys.push_back(leaf->KeyAt(i).ToString());
      }
      next = leaf->GetNextPageId();
    } else {
      auto *internal = reinterpret_cast<Internal *>(node);
      for (int i = 0; i < internal->GetSize(); ++i) {
        if (i > 0) {
          keys.push_back(internal->KeyAt(i).ToString());
        }
        children.push_back(internal->ValueAt(i));
        pending.emplace(internal->ValueAt(i), depth + 1);
      }
    }
    WriteArray(out, keys);
    out << ",\"children\":";
    WriteArray(out, children);
    out << ",\"next\":" << next << '}';
    bpm->UnpinPage(id, false);
  }
  for (size_t i = 0; i < bpm->GetPoolSize(); ++i) {
    BUSTUB_ENSURE(bpm->GetPages()[i].GetPinCount() == 0, "demo left a page pinned");
  }
  out << "],\"height\":" << height << ",\"leaves\":" << leaves << ",\"pins\":0}";
  std::cout << action << ' ' << operand << " | root=" << root << " height=" << height << " leaves=" << leaves
            << " keys=" << scan.size() << " pins=0 | ";
  WriteArray(std::cout, scan);
  std::cout << '\n';
}
}  // namespace

void RunDemo(const std::string &path) {
  DiskManagerUnlimitedMemory disk;
  BufferPoolManagerInstance bpm(64, &disk);
  auto schema = ParseCreateStatement("a bigint");
  Comparator comparator(schema.get());
  Tree tree("p2_demo", &bpm, comparator, 3, 4);
  page_id_t header_id;
  BUSTUB_ENSURE(bpm.NewPage(&header_id) != nullptr && header_id == HEADER_PAGE_ID, "demo must reserve header");
  bpm.UnpinPage(header_id, true);
  std::ofstream out(path);
  BUSTUB_ENSURE(out.is_open(), "cannot open demo output");
  out << "{\"leaf_capacity\":3,\"internal_capacity\":4,\"frames\":64,\"snapshots\":[\n";
  std::set<int64_t> expected;
  Snapshot(out, &tree, &bpm, expected, "empty", 0, true);
  for (int64_t key : {20, 10, 30, 40, 50, 60, 70, 80, 90, 100}) {
    BUSTUB_ENSURE(tree.Insert(MakeKey(key), RID(key)), "demo insertion failed");
    expected.insert(key);
    Snapshot(out, &tree, &bpm, expected, "insert", key, false);
  }
  BUSTUB_ENSURE(!tree.Insert(MakeKey(30), RID(999)), "duplicate key must be rejected");
  Snapshot(out, &tree, &bpm, expected, "duplicate", 30, false);
  for (int64_t key : {20, 10, 30, 40, 50, 60, 70, 80, 90, 100}) {
    tree.Remove(MakeKey(key));
    expected.erase(key);
    Snapshot(out, &tree, &bpm, expected, "delete", key, false);
  }
  BUSTUB_ENSURE(tree.Insert(MakeKey(25), RID(25)), "reinsertion after empty tree failed");
  expected.insert(25);
  Snapshot(out, &tree, &bpm, expected, "reinsert", 25, false);
  out << "\n]}\n";
  std::cout
      << "PASS: 23 actual tree snapshots; scan, seek, point lookup and pins checked against an independent set.\n";
}
}  // namespace bustub

auto main(int argc, char **argv) -> int {
  BUSTUB_ENSURE(argc == 2, "usage: p2_demo output.json");
  bustub::RunDemo(argv[1]);
  return 0;
}
