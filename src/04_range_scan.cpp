// =============================================================================
// 04_range_scan.cpp
//
// The feature that gives the B+ tree its "+": the linked list of leaves, and the
// fast RANGE SCAN it enables.
//
// A range scan answers "give me every key from lo up to hi, in order". This is
// the bread and butter of databases: "all orders between two dates", "all users
// with id in this range", "the next 20 rows after this one". A plain binary
// search tree can do it, but awkwardly: after finding lo it must climb up and
// down the tree repeatedly to visit successors (an in-order traversal with lots
// of pointer chasing across levels).
//
// A B+ tree makes it trivial. Because every leaf points to the next leaf to its
// right (a singly linked list threaded through the bottom of the tree), a range
// scan is:
//   1. Descend from the root ONCE to find the leaf containing lo. That costs
//      O(height), just like a point lookup.
//   2. Walk RIGHT along the leaf chain, emitting keys, until you pass hi. That
//      costs O(number of results). No more tree navigation at all.
//
// So a range scan is one downward walk plus a straight-line stroll through the
// leaves. That is why B+ trees dominate for ordered and range-heavy workloads.
//
// Build and run:
//   g++ -std=c++17 -O2 -o bin/04_range_scan src/04_range_scan.cpp
//   ./bin/04_range_scan
// =============================================================================

#include <algorithm>
#include <iostream>
#include <string>
#include <utility>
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

    // Return every (key, value) with lo <= key < hi, in sorted order, and count
    // how many leaves we touched so we can see the cost.
    std::vector<std::pair<int,std::string>> range(int lo, int hi, int& leaves_visited) const {
        std::vector<std::pair<int,std::string>> out;
        leaves_visited = 0;

        // Step 1: one descent to the leaf that could contain lo.
        Node* n = root_;
        while (!n->leaf) {
            int i = (int)(std::upper_bound(n->keys.begin(), n->keys.end(), lo) - n->keys.begin());
            n = n->children[i];
        }
        // Step 2: stroll right along the leaf chain until we pass hi.
        while (n) {
            ++leaves_visited;
            for (int i = 0; i < (int)n->keys.size(); ++i)
                if (n->keys[i] >= lo && n->keys[i] < hi) out.emplace_back(n->keys[i], n->values[i]);
            if (!n->keys.empty() && n->keys.back() >= hi) break; // no later leaf can help
            n = n->next;                                          // follow the link
        }
        return out;
    }

    void print_leaf_chain() const {
        Node* n = root_;
        while (!n->leaf) n = n->children.front();
        std::cout << "  leaf chain: ";
        while (n) {
            std::cout << "[";
            for (size_t i = 0; i < n->keys.size(); ++i) { std::cout << n->keys[i]; if (i + 1 < n->keys.size()) std::cout << " "; }
            std::cout << "]";
            n = n->next;
            if (n) std::cout << " -> ";
        }
        std::cout << "\n";
    }

    int leaf_count() const {
        Node* n = root_;
        while (!n->leaf) n = n->children.front();
        int c = 0;
        while (n) { ++c; n = n->next; }
        return c;
    }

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
            int mid = (int)n->keys.size() / 2;
            Node* r = new Node(true);
            r->keys.assign(n->keys.begin() + mid, n->keys.end());
            r->values.assign(n->values.begin() + mid, n->values.end());
            n->keys.resize(mid); n->values.resize(mid);
            r->next = n->next; n->next = r;
            return {true, r->keys.front(), r};
        }
        int ci = (int)(std::upper_bound(n->keys.begin(), n->keys.end(), key) - n->keys.begin());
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

    void destroy(Node* n) { if (!n->leaf) for (Node* c : n->children) destroy(c); delete n; }
};

int main() {
    BPlusTree tree(5);

    // Insert the multiples of 3 from 3 to 60, so we have a predictable spread.
    for (int k = 3; k <= 60; k += 3) tree.insert(k, "item" + std::to_string(k));

    std::cout << "A B+ tree holding the multiples of 3 up to 60.\n";
    std::cout << "There are " << tree.leaf_count() << " leaves, threaded into one chain:\n\n";
    tree.print_leaf_chain();

    std::cout << "\nRange scans (descend once, then walk the leaf chain):\n\n";
    struct Q { int lo, hi; };
    for (Q q : {Q{20, 40}, Q{1, 15}, Q{45, 100}, Q{31, 32}}) {
        int leaves_visited = 0;
        auto res = tree.range(q.lo, q.hi, leaves_visited);
        std::cout << "  range [" << q.lo << ", " << q.hi << "): ";
        for (auto& [k, v] : res) std::cout << k << " ";
        std::cout << "  (" << res.size() << " keys, touched " << leaves_visited << " leaves)\n";
    }

    std::cout << "\nEven the last query, an empty range [31, 32), costs just one descent and\n"
                 "a short hop along the chain (it lands in the leaf just left of the gap,\n"
                 "steps once, and stops). The scan cost tracks the number of RESULTS plus a\n"
                 "small constant, not the size of the tree, because after the first leaf we\n"
                 "only follow next pointers. That is the payoff of chaining the leaves.\n";
    return 0;
}
