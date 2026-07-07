// =============================================================================
// 05_bplus_tree.cpp
//
// The capstone: a complete, working B+ tree used as an ordered key/value map.
// It brings together every idea from the earlier files into one class:
//
//   search  (doc 01) : descend from the root, binary-search the leaf.
//   insert  (doc 02) : insert into a leaf, split upward on overflow.
//   erase   (doc 03) : remove from a leaf, borrow or merge on underflow.
//   range   (doc 04) : one descent, then a walk along the linked leaves.
//
// This is a self-contained, in-memory ordered map. Keys are int and values are
// std::string here, but the structure is exactly what a database uses for a
// primary-key index. The public API is small:
//
//   put(key, value)      insert or overwrite
//   get(key, out) -> bool  point lookup
//   contains(key) -> bool
//   erase(key) -> bool     delete, returns whether the key existed
//   range(lo, hi)          all pairs with lo <= key < hi, in order
//   size(), height(), validate()
//
// The order (maximum children per node) is a constructor parameter. In a real
// on-disk engine the order is chosen so that one node fills one disk page; see
// doc 06 for that connection.
//
// Build and run:
//   g++ -std=c++17 -O2 -o bin/05_bplus_tree src/05_bplus_tree.cpp
//   ./bin/05_bplus_tree
// =============================================================================

#include <algorithm>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class BPlusTree {
public:
    explicit BPlusTree(int order = 6) : order_(order) { root_ = new Node(true); }
    ~BPlusTree() { destroy(root_); }
    BPlusTree(const BPlusTree&) = delete;
    BPlusTree& operator=(const BPlusTree&) = delete;

    // Insert a new key or overwrite an existing one.
    void put(int key, const std::string& value) {
        bool inserted = false;
        Split s = insert_rec(root_, key, value, inserted);
        if (s.did) {
            Node* nr = new Node(false);
            nr->keys.push_back(s.sep);
            nr->children.push_back(root_);
            nr->children.push_back(s.right);
            root_ = nr;
        }
        if (inserted) ++size_;
    }

    // Point lookup. Returns true and fills out on a hit.
    bool get(int key, std::string& out) const {
        Node* n = root_;
        while (!n->leaf) n = n->children[upper(n->keys, key)];
        int i = lower(n->keys, key);
        if (i < (int)n->keys.size() && n->keys[i] == key) { out = n->values[i]; return true; }
        return false;
    }

    bool contains(int key) const { std::string tmp; return get(key, tmp); }

    // Delete a key. Returns true if it was present.
    bool erase(int key) {
        bool found = erase_rec(root_, key);
        if (found) {
            --size_;
            if (!root_->leaf && root_->children.size() == 1) {
                Node* only = root_->children.front();
                delete root_;
                root_ = only;
            }
        }
        return found;
    }

    // All (key, value) pairs with lo <= key < hi, in ascending key order.
    std::vector<std::pair<int,std::string>> range(int lo, int hi) const {
        std::vector<std::pair<int,std::string>> out;
        Node* n = root_;
        while (!n->leaf) n = n->children[upper(n->keys, lo)];
        while (n) {
            for (int i = 0; i < (int)n->keys.size(); ++i)
                if (n->keys[i] >= lo && n->keys[i] < hi) out.emplace_back(n->keys[i], n->values[i]);
            if (!n->keys.empty() && n->keys.back() >= hi) break;
            n = n->next;
        }
        return out;
    }

    std::size_t size() const { return size_; }
    int height() const { int h = 1; Node* n = root_; while (!n->leaf) { n = n->children.front(); ++h; } return h; }

    // Returns "" if every B+ tree invariant holds, else a description of the fault.
    std::string validate() const {
        int leaf_depth = -1; std::string err;
        if (!check_node(root_, 0, leaf_depth, true, std::nullopt, std::nullopt, err)) return err;
        Node* n = root_; while (!n->leaf) n = n->children.front();
        int prev = std::numeric_limits<int>::min(); bool first = true; std::size_t count = 0;
        while (n) { for (int k : n->keys) { if (!first && k <= prev) return "leaf chain not increasing"; prev = k; first = false; ++count; } n = n->next; }
        if (count != size_) return "size mismatch vs leaf chain";
        return "";
    }

private:
    struct Node {
        bool leaf;
        std::vector<int> keys;
        std::vector<std::string> values;
        std::vector<Node*> children;
        Node* next = nullptr;
        explicit Node(bool l) : leaf(l) {}
    };
    struct Split { bool did = false; int sep = 0; Node* right = nullptr; };

    int order_;
    Node* root_;
    std::size_t size_ = 0;

    int max_keys() const { return order_ - 1; }
    int min_keys() const { return (order_ - 1) / 2; }
    static int upper(const std::vector<int>& v, int k) { return (int)(std::upper_bound(v.begin(), v.end(), k) - v.begin()); }
    static int lower(const std::vector<int>& v, int k) { return (int)(std::lower_bound(v.begin(), v.end(), k) - v.begin()); }

    Split insert_rec(Node* n, int key, const std::string& value, bool& inserted) {
        if (n->leaf) {
            int i = lower(n->keys, key);
            if (i < (int)n->keys.size() && n->keys[i] == key) { n->values[i] = value; return {}; }
            n->keys.insert(n->keys.begin() + i, key);
            n->values.insert(n->values.begin() + i, value);
            inserted = true;
            if ((int)n->keys.size() <= max_keys()) return {};
            int mid = (int)n->keys.size() / 2;
            Node* r = new Node(true);
            r->keys.assign(n->keys.begin() + mid, n->keys.end());
            r->values.assign(n->values.begin() + mid, n->values.end());
            n->keys.resize(mid); n->values.resize(mid);
            r->next = n->next; n->next = r;
            return {true, r->keys.front(), r};
        }
        int ci = upper(n->keys, key);
        Split s = insert_rec(n->children[ci], key, value, inserted);
        if (!s.did) return {};
        n->keys.insert(n->keys.begin() + ci, s.sep);
        n->children.insert(n->children.begin() + ci + 1, s.right);
        if ((int)n->keys.size() <= max_keys()) return {};
        int mid = (int)n->keys.size() / 2;
        int up = n->keys[mid];
        Node* r = new Node(false);
        r->keys.assign(n->keys.begin() + mid + 1, n->keys.end());
        r->children.assign(n->children.begin() + mid + 1, n->children.end());
        n->keys.resize(mid); n->children.resize(mid + 1);
        return {true, up, r};
    }

    bool erase_rec(Node* n, int key) {
        if (n->leaf) {
            int i = lower(n->keys, key);
            if (i >= (int)n->keys.size() || n->keys[i] != key) return false;
            n->keys.erase(n->keys.begin() + i);
            n->values.erase(n->values.begin() + i);
            return true;
        }
        int ci = upper(n->keys, key);
        bool found = erase_rec(n->children[ci], key);
        if (found && (int)n->children[ci]->keys.size() < min_keys()) fix_child(n, ci);
        return found;
    }

    void fix_child(Node* parent, int ci) {
        Node* child = parent->children[ci];
        Node* left = ci > 0 ? parent->children[ci - 1] : nullptr;
        Node* right = ci + 1 < (int)parent->children.size() ? parent->children[ci + 1] : nullptr;
        if (child->leaf) {
            if (left && (int)left->keys.size() > min_keys()) {
                child->keys.insert(child->keys.begin(), left->keys.back());
                child->values.insert(child->values.begin(), left->values.back());
                left->keys.pop_back(); left->values.pop_back();
                parent->keys[ci - 1] = child->keys.front();
            } else if (right && (int)right->keys.size() > min_keys()) {
                child->keys.push_back(right->keys.front());
                child->values.push_back(right->values.front());
                right->keys.erase(right->keys.begin()); right->values.erase(right->values.begin());
                parent->keys[ci] = right->keys.front();
            } else if (left) {
                left->keys.insert(left->keys.end(), child->keys.begin(), child->keys.end());
                left->values.insert(left->values.end(), child->values.begin(), child->values.end());
                left->next = child->next; delete child;
                parent->keys.erase(parent->keys.begin() + (ci - 1));
                parent->children.erase(parent->children.begin() + ci);
            } else {
                child->keys.insert(child->keys.end(), right->keys.begin(), right->keys.end());
                child->values.insert(child->values.end(), right->values.begin(), right->values.end());
                child->next = right->next; delete right;
                parent->keys.erase(parent->keys.begin() + ci);
                parent->children.erase(parent->children.begin() + (ci + 1));
            }
        } else {
            if (left && (int)left->keys.size() > min_keys()) {
                child->keys.insert(child->keys.begin(), parent->keys[ci - 1]);
                child->children.insert(child->children.begin(), left->children.back());
                parent->keys[ci - 1] = left->keys.back();
                left->keys.pop_back(); left->children.pop_back();
            } else if (right && (int)right->keys.size() > min_keys()) {
                child->keys.push_back(parent->keys[ci]);
                child->children.push_back(right->children.front());
                parent->keys[ci] = right->keys.front();
                right->keys.erase(right->keys.begin()); right->children.erase(right->children.begin());
            } else if (left) {
                left->keys.push_back(parent->keys[ci - 1]);
                left->keys.insert(left->keys.end(), child->keys.begin(), child->keys.end());
                left->children.insert(left->children.end(), child->children.begin(), child->children.end());
                delete child;
                parent->keys.erase(parent->keys.begin() + (ci - 1));
                parent->children.erase(parent->children.begin() + ci);
            } else {
                child->keys.push_back(parent->keys[ci]);
                child->keys.insert(child->keys.end(), right->keys.begin(), right->keys.end());
                child->children.insert(child->children.end(), right->children.begin(), right->children.end());
                delete right;
                parent->keys.erase(parent->keys.begin() + ci);
                parent->children.erase(parent->children.begin() + (ci + 1));
            }
        }
    }

    bool check_node(Node* n, int depth, int& leaf_depth, bool is_root,
                    std::optional<int> lo, std::optional<int> hi, std::string& err) const {
        for (int i = 1; i < (int)n->keys.size(); ++i)
            if (n->keys[i-1] >= n->keys[i]) { err = "keys not sorted"; return false; }
        for (int k : n->keys) {
            if (lo && k < *lo) { err = "key below lower bound"; return false; }
            if (hi && k >= *hi) { err = "key at/above upper bound"; return false; }
        }
        if (n->leaf) {
            if (leaf_depth == -1) leaf_depth = depth;
            else if (leaf_depth != depth) { err = "leaves at differing depths"; return false; }
            if (!is_root && (int)n->keys.size() < min_keys()) { err = "leaf underflow"; return false; }
            if ((int)n->keys.size() > max_keys()) { err = "leaf overflow"; return false; }
            if (n->keys.size() != n->values.size()) { err = "kv mismatch"; return false; }
            return true;
        }
        if ((int)n->children.size() != (int)n->keys.size() + 1) { err = "child count wrong"; return false; }
        if (!is_root && (int)n->keys.size() < min_keys()) { err = "internal underflow"; return false; }
        if ((int)n->keys.size() > max_keys()) { err = "internal overflow"; return false; }
        if (is_root && n->children.size() < 2) { err = "root <2 children"; return false; }
        for (int i = 0; i < (int)n->children.size(); ++i) {
            std::optional<int> clo = (i == 0) ? lo : std::optional<int>(n->keys[i-1]);
            std::optional<int> chi = (i == (int)n->keys.size()) ? hi : std::optional<int>(n->keys[i]);
            if (!check_node(n->children[i], depth + 1, leaf_depth, false, clo, chi, err)) return false;
        }
        return true;
    }

    void destroy(Node* n) { if (!n->leaf) for (Node* c : n->children) destroy(c); delete n; }
};

int main() {
    BPlusTree tree(6);   // order 6: up to 5 keys per node

    std::cout << "Inserting 500 keys (0, 2, 4, ... 998) with string values...\n";
    for (int k = 0; k < 1000; k += 2) tree.put(k, "row#" + std::to_string(k));
    std::cout << "  size = " << tree.size() << ", height = " << tree.height()
              << ", valid = " << (tree.validate().empty() ? "yes" : tree.validate()) << "\n";
    std::cout << "  (500 keys held in a tree only " << tree.height()
              << " levels deep: that shallowness is the point.)\n\n";

    std::cout << "Point lookups:\n";
    for (int k : {0, 500, 999, 998}) {
        std::string v;
        bool ok = tree.get(k, v);
        std::cout << "  get(" << k << ") -> " << (ok ? ("\"" + v + "\"") : std::string("absent"))
                  << (k % 2 ? "  (odd key, never inserted)" : "") << "\n";
    }

    std::cout << "\nOverwrite: put(500, \"UPDATED\") then get(500):\n";
    tree.put(500, "UPDATED");
    std::string v; tree.get(500, v);
    std::cout << "  get(500) -> \"" << v << "\", size still " << tree.size() << " (overwrite, not insert)\n";

    std::cout << "\nRange scan [100, 130):\n  ";
    for (auto& [k, val] : tree.range(100, 130)) std::cout << k << " ";
    std::cout << "\n";

    std::cout << "\nDeleting every key from 0 to 400 (evens)...\n";
    for (int k = 0; k <= 400; k += 2) tree.erase(k);
    std::cout << "  size = " << tree.size() << ", height = " << tree.height()
              << ", valid = " << (tree.validate().empty() ? "yes" : tree.validate()) << "\n";
    std::cout << "  get(200) -> " << (tree.contains(200) ? "present" : "absent")
              << ", get(500) -> " << (tree.contains(500) ? "present" : "absent") << "\n";

    std::cout << "\nRange scan [396, 410) after those deletes:\n  ";
    for (auto& [k, val] : tree.range(396, 410)) std::cout << k << " ";
    std::cout << "\n\n";

    std::cout << "A complete ordered map backed by a B+ tree: fast point lookups, fast\n"
                 "ordered range scans, and O(log n) inserts and deletes that keep the tree\n"
                 "perfectly balanced. The invariant checker confirmed correctness at every\n"
                 "milestone above.\n";
    return 0;
}
