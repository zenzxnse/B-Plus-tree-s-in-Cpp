// =============================================================================
// 03_bplus_delete.cpp
//
// Deletion, the hardest B+ tree operation, and the two repairs that keep the
// tree balanced when a node gets too empty: BORROW and MERGE.
//
// Just as a node may overflow on insert and need a SPLIT, a node may UNDERFLOW on
// delete: drop below the minimum number of keys a non-root node must hold. With
// order m, a node must keep at least floor((m-1)/2) keys. When a node underflows,
// we repair it in one of two ways, preferring the cheaper one:
//
//   BORROW (rotate): if an adjacent sibling has more than the minimum, move one
//     key over through the parent. The parent's separator is updated. Cheap: no
//     nodes are destroyed, and the fix stops here.
//
//   MERGE (coalesce): if no sibling can spare a key, fold this node and a sibling
//     back into a single node, pulling the parent's separator down between them
//     (for internal nodes) or just concatenating (for leaves). This removes one
//     child from the parent, which may cause the PARENT to underflow, so the
//     repair can cascade upward. If the root ends up with a single child, we
//     delete the root and that child becomes the new root: the tree shrinks by
//     one level. This is the mirror image of a root split.
//
// This program instruments those repairs so you can watch them fire, and it
// validates the tree's invariants after every deletion.
//
// Build and run:
//   g++ -std=c++17 -O2 -o bin/03_bplus_delete src/03_bplus_delete.cpp
//   ./bin/03_bplus_delete
// =============================================================================

#include <algorithm>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

struct Node {
    bool leaf;
    std::vector<int> keys;
    std::vector<std::string> values;
    std::vector<Node*> children;
    Node* next = nullptr;
    explicit Node(bool is_leaf) : leaf(is_leaf) {}
};

class BPlusTree {
public:
    explicit BPlusTree(int order) : order_(order) { root_ = new Node(true); }
    ~BPlusTree() { destroy(root_); }

    void insert(int key, const std::string& value) {
        Split s = insert_rec(root_, key, value);
        if (s.did) {
            Node* nr = new Node(false);
            nr->keys.push_back(s.sep);
            nr->children.push_back(root_);
            nr->children.push_back(s.right);
            root_ = nr;
        }
    }

    bool erase(int key) {
        bool found = erase_rec(root_, key);
        if (!root_->leaf && root_->children.size() == 1) {
            Node* only = root_->children.front();
            delete root_;
            root_ = only;
            std::cout << "    (root had one child: tree shrank to height " << height() << ")\n";
        }
        return found;
    }

    void print() const {
        std::vector<Node*> level = {root_};
        int depth = 0;
        while (!level.empty()) {
            std::cout << "  level " << depth << (level[0]->leaf ? " (leaves): " : " (internal): ");
            std::vector<Node*> next;
            for (Node* n : level) {
                std::cout << "[";
                for (size_t i = 0; i < n->keys.size(); ++i) { std::cout << n->keys[i]; if (i + 1 < n->keys.size()) std::cout << " "; }
                std::cout << "] ";
                if (!n->leaf) for (Node* c : n->children) next.push_back(c);
            }
            std::cout << "\n"; level = next; ++depth;
        }
    }

    int height() const { int h = 1; Node* n = root_; while (!n->leaf) { n = n->children.front(); ++h; } return h; }

    // Returns "" if the tree satisfies every B+ tree invariant, else an error.
    std::string check() const {
        int leaf_depth = -1; std::string err;
        if (!check_node(root_, 0, leaf_depth, true, std::nullopt, std::nullopt, err)) return err;
        return "";
    }

private:
    struct Split { bool did = false; int sep = 0; Node* right = nullptr; };

    int order_;
    Node* root_;
    int max_keys() const { return order_ - 1; }
    int min_keys() const { return (order_ - 1) / 2; }

    static int upper(const std::vector<int>& v, int k) { return (int)(std::upper_bound(v.begin(), v.end(), k) - v.begin()); }
    static int lower(const std::vector<int>& v, int k) { return (int)(std::lower_bound(v.begin(), v.end(), k) - v.begin()); }

    Split insert_rec(Node* n, int key, const std::string& value) {
        if (n->leaf) {
            int i = lower(n->keys, key);
            if (i < (int)n->keys.size() && n->keys[i] == key) { n->values[i] = value; return {}; }
            n->keys.insert(n->keys.begin() + i, key);
            n->values.insert(n->values.begin() + i, value);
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
        Split s = insert_rec(n->children[ci], key, value);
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
                std::cout << "    (borrow: leaf took key " << left->keys.back() << " from left sibling)\n";
                child->keys.insert(child->keys.begin(), left->keys.back());
                child->values.insert(child->values.begin(), left->values.back());
                left->keys.pop_back(); left->values.pop_back();
                parent->keys[ci - 1] = child->keys.front();
            } else if (right && (int)right->keys.size() > min_keys()) {
                std::cout << "    (borrow: leaf took key " << right->keys.front() << " from right sibling)\n";
                child->keys.push_back(right->keys.front());
                child->values.push_back(right->values.front());
                right->keys.erase(right->keys.begin()); right->values.erase(right->values.begin());
                parent->keys[ci] = right->keys.front();
            } else if (left) {
                std::cout << "    (merge: leaf folded into its left sibling)\n";
                left->keys.insert(left->keys.end(), child->keys.begin(), child->keys.end());
                left->values.insert(left->values.end(), child->values.begin(), child->values.end());
                left->next = child->next; delete child;
                parent->keys.erase(parent->keys.begin() + (ci - 1));
                parent->children.erase(parent->children.begin() + ci);
            } else {
                std::cout << "    (merge: right sibling folded into this leaf)\n";
                child->keys.insert(child->keys.end(), right->keys.begin(), right->keys.end());
                child->values.insert(child->values.end(), right->values.begin(), right->values.end());
                child->next = right->next; delete right;
                parent->keys.erase(parent->keys.begin() + ci);
                parent->children.erase(parent->children.begin() + (ci + 1));
            }
        } else {
            if (left && (int)left->keys.size() > min_keys()) {
                std::cout << "    (borrow: internal node rotated a key through the parent from the left)\n";
                child->keys.insert(child->keys.begin(), parent->keys[ci - 1]);
                child->children.insert(child->children.begin(), left->children.back());
                parent->keys[ci - 1] = left->keys.back();
                left->keys.pop_back(); left->children.pop_back();
            } else if (right && (int)right->keys.size() > min_keys()) {
                std::cout << "    (borrow: internal node rotated a key through the parent from the right)\n";
                child->keys.push_back(parent->keys[ci]);
                child->children.push_back(right->children.front());
                parent->keys[ci] = right->keys.front();
                right->keys.erase(right->keys.begin()); right->children.erase(right->children.begin());
            } else if (left) {
                std::cout << "    (merge: internal node folded into left sibling, separator pulled down)\n";
                left->keys.push_back(parent->keys[ci - 1]);
                left->keys.insert(left->keys.end(), child->keys.begin(), child->keys.end());
                left->children.insert(left->children.end(), child->children.begin(), child->children.end());
                delete child;
                parent->keys.erase(parent->keys.begin() + (ci - 1));
                parent->children.erase(parent->children.begin() + ci);
            } else {
                std::cout << "    (merge: right sibling folded in, separator pulled down)\n";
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
            return true;
        }
        if ((int)n->children.size() != (int)n->keys.size() + 1) { err = "child count wrong"; return false; }
        if (!is_root && (int)n->keys.size() < min_keys()) { err = "internal underflow"; return false; }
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
    // ---- Phase 1: leaf-level borrows and merges, shown in full ----
    std::cout << "PHASE 1: watch leaf borrows and merges (order 5, tree of 1..16)\n\n";
    BPlusTree tree(5);   // order 5: at most 4 keys, at least 2 keys per non-root node
    for (int i = 1; i <= 16; ++i) tree.insert(i, "v" + std::to_string(i));
    tree.print();
    std::cout << "  invariants valid: " << (tree.check().empty() ? "yes" : tree.check()) << "\n\n";

    for (int k : {1, 3, 5, 7, 9}) {
        std::cout << "erase(" << k << "):\n";
        tree.erase(k);
        tree.print();
        std::string e = tree.check();
        std::cout << "  invariants valid: " << (e.empty() ? "yes" : e) << "\n\n";
    }

    // ---- Phase 2: a taller tree, to trigger internal merges and a root shrink ----
    std::cout << "\nPHASE 2: a taller tree (order 5, keys 1..40) deleted down to nothing,\n"
                 "to trigger internal-node repairs and height shrinks.\n\n";
    BPlusTree big(5);
    for (int i = 1; i <= 40; ++i) big.insert(i, "v" + std::to_string(i));
    std::cout << "After inserting 1..40, height = " << big.height() << ":\n";
    big.print();
    std::cout << "  invariants valid: " << (big.check().empty() ? "yes" : big.check()) << "\n\n";

    std::cout << "Deleting from the top down, 38..1 (printing only the repair events):\n";
    for (int k = 38; k >= 1; --k) {
        big.erase(k);                          // repair messages print themselves
        std::string e = big.check();
        if (!e.empty()) { std::cout << "  INVARIANT BROKEN after erase(" << k << "): " << e << "\n"; return 1; }
    }
    std::cout << "\nAfter deleting 38..1, height = " << big.height() << ", two keys remain:\n";
    big.print();
    std::cout << "  invariants valid: " << (big.check().empty() ? "yes" : big.check()) << "\n";

    std::cout << "\nEvery deletion left the tree balanced and valid. Borrows fixed small\n"
                 "shortfalls cheaply; merges handled the cases where no sibling could\n"
                 "spare a key, cascading up through internal nodes and shrinking the\n"
                 "tree's height when the root was left with a single child.\n";
    return 0;
}
