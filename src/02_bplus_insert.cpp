// =============================================================================
// 02_bplus_insert.cpp
//
// Insertion, and the operation that keeps a B+ tree balanced: the SPLIT.
//
// A B+ tree never gets taller by growing a branch longer than its neighbors.
// Instead it stays perfectly balanced by splitting full nodes and, only when the
// ROOT itself splits, growing by exactly one level at the top. That is the whole
// trick behind "always balanced".
//
// THE RULES (order m means at most m-1 keys per node; here m = 4, so max 3 keys)
//   1. Find the leaf where the key belongs and insert it in sorted position.
//   2. If that leaf now has too many keys, SPLIT it into two leaves and COPY the
//      first key of the new right leaf UP into the parent as a new signpost.
//   3. Inserting that signpost may overflow the parent. If so, SPLIT the internal
//      node too, but this time the middle key MOVES UP (it is not copied), because
//      internal keys are only signposts, not data.
//   4. If the root splits, create a brand new root with a single signpost and two
//      children. This is the ONLY way the tree gets taller.
//
// Leaf split COPIES the separator up; internal split MOVES it up. That asymmetry
// exists because a value must always remain present in a leaf, while a signpost
// need not be duplicated.
//
// Build and run:
//   g++ -std=c++17 -O2 -o bin/02_bplus_insert src/02_bplus_insert.cpp
//   ./bin/02_bplus_insert
// =============================================================================

#include <algorithm>
#include <iostream>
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
        if (s.did) {                     // the root split: make a new root, height + 1
            Node* nr = new Node(false);
            nr->keys.push_back(s.sep);
            nr->children.push_back(root_);
            nr->children.push_back(s.right);
            root_ = nr;
            std::cout << "    (root split: tree grew to height " << height() << ")\n";
        }
    }

    void print() const {
        std::vector<Node*> level = {root_};
        int depth = 0;
        while (!level.empty()) {
            std::cout << "  level " << depth << (level[0]->leaf ? " (leaves): " : " (internal): ");
            std::vector<Node*> next;
            for (Node* n : level) {
                std::cout << "[";
                for (size_t i = 0; i < n->keys.size(); ++i) {
                    std::cout << n->keys[i];
                    if (i + 1 < n->keys.size()) std::cout << " ";
                }
                std::cout << "] ";
                if (!n->leaf) for (Node* c : n->children) next.push_back(c);
            }
            std::cout << "\n";
            level = next;
            ++depth;
        }
    }

    int height() const { int h = 1; Node* n = root_; while (!n->leaf) { n = n->children.front(); ++h; } return h; }

private:
    struct Split { bool did = false; int sep = 0; Node* right = nullptr; };

    int order_;
    Node* root_;
    int max_keys() const { return order_ - 1; }

    Split insert_rec(Node* n, int key, const std::string& value) {
        if (n->leaf) {
            int i = (int)(std::lower_bound(n->keys.begin(), n->keys.end(), key) - n->keys.begin());
            if (i < (int)n->keys.size() && n->keys[i] == key) { n->values[i] = value; return {}; }
            n->keys.insert(n->keys.begin() + i, key);
            n->values.insert(n->values.begin() + i, value);
            if ((int)n->keys.size() <= max_keys()) return {};

            // SPLIT LEAF: right half moves out; copy the right's first key upward.
            int mid = (int)n->keys.size() / 2;
            Node* r = new Node(true);
            r->keys.assign(n->keys.begin() + mid, n->keys.end());
            r->values.assign(n->values.begin() + mid, n->values.end());
            n->keys.resize(mid); n->values.resize(mid);
            r->next = n->next; n->next = r;              // keep the leaf chain intact
            std::cout << "    (leaf split: new signpost " << r->keys.front() << " copied up)\n";
            return {true, r->keys.front(), r};
        }

        int ci = (int)(std::upper_bound(n->keys.begin(), n->keys.end(), key) - n->keys.begin());
        Split s = insert_rec(n->children[ci], key, value);
        if (!s.did) return {};

        // A child split: absorb its pushed-up separator and new right child.
        n->keys.insert(n->keys.begin() + ci, s.sep);
        n->children.insert(n->children.begin() + ci + 1, s.right);
        if ((int)n->keys.size() <= max_keys()) return {};

        // SPLIT INTERNAL: the middle key MOVES up (it is only a signpost).
        int mid = (int)n->keys.size() / 2;
        int up = n->keys[mid];
        Node* r = new Node(false);
        r->keys.assign(n->keys.begin() + mid + 1, n->keys.end());
        r->children.assign(n->children.begin() + mid + 1, n->children.end());
        n->keys.resize(mid); n->children.resize(mid + 1);
        std::cout << "    (internal split: middle key " << up << " moved up)\n";
        return {true, up, r};
    }

    void destroy(Node* n) { if (!n->leaf) for (Node* c : n->children) destroy(c); delete n; }
};

int main() {
    BPlusTree tree(4);   // order 4: at most 3 keys per node

    // Insert keys one at a time and watch the structure evolve. The values are
    // just labels so the tree has something to store.
    int keys[] = {10, 20, 5, 30, 25, 35, 40, 15, 45, 50, 55, 60, 1, 2, 3};
    for (int k : keys) {
        std::cout << "insert(" << k << "):\n";
        tree.insert(k, "v" + std::to_string(k));
        tree.print();
        std::cout << "\n";
    }

    std::cout << "Final tree height: " << tree.height() << " levels.\n";
    std::cout << "\nEvery leaf ended at the same depth without us ever balancing by hand.\n"
                 "Splits did all the work: leaves split and copied a signpost up, internal\n"
                 "nodes split and moved a key up, and the rare root split added a level.\n";
    return 0;
}
