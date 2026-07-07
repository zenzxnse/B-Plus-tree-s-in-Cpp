// =============================================================================
// 01_node_anatomy.cpp
//
// The anatomy of a B+ tree, and how a search walks it.
//
//   B+ tree = a balanced, sorted tree designed so that each node fills one
//             disk page, keeping the tree very shallow so lookups touch only a
//             few pages. It is the workhorse index of relational databases
//             (PostgreSQL, MySQL/InnoDB, SQLite, Oracle) and of most file
//             systems' directory and extent indexes.
//
// The "+" distinguishes it from a plain B-tree. In a B+ tree:
//   1. ALL values live in the LEAF nodes. Internal nodes hold ONLY keys, which
//      act as signposts ("go left if less than 30, else go right").
//   2. The leaves are chained together in a linked list, so once you find the
//      first key of a range you can walk the rest in order without going back
//      up the tree. That is what makes range scans fast.
//
// This file builds a small tree BY HAND (no insertion logic yet, that is doc 02)
// so you can see the two node types, the signpost keys, the leaf chain, and how
// a point search descends from the root. Order = 4 here, meaning a node holds at
// most 3 keys.
//
// Build and run:
//   g++ -std=c++17 -O2 -o bin/01_node_anatomy src/01_node_anatomy.cpp
//   ./bin/01_node_anatomy
// =============================================================================

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

// A node is either an INTERNAL node (keys + child pointers, no values) or a
// LEAF node (keys + the values that go with them, plus a link to the next leaf).
// We use one struct with a "leaf" flag to keep it simple and readable.
struct Node {
    bool leaf;
    std::vector<int> keys;          // signposts (internal) or actual keys (leaf)
    std::vector<std::string> values;// used only in leaves; keys[i] maps to values[i]
    std::vector<Node*> children;    // used only in internal nodes
    Node* next = nullptr;           // used only in leaves: the next leaf to the right
    explicit Node(bool is_leaf) : leaf(is_leaf) {}
};

// -----------------------------------------------------------------------------
// SEARCH. In an internal node we must pick which child to descend into. The rule:
// find the first signpost key strictly greater than our search key; the child in
// that slot covers our key. std::upper_bound does exactly this in O(log fanout).
// In a leaf we do a binary search for the exact key.
// -----------------------------------------------------------------------------
bool search(Node* root, int key, std::string& out_value) {
    Node* n = root;
    while (!n->leaf) {
        int i = (int)(std::upper_bound(n->keys.begin(), n->keys.end(), key) - n->keys.begin());
        n = n->children[i];         // descend into the covering child
    }
    // Now n is the leaf that must hold the key if it exists anywhere.
    int i = (int)(std::lower_bound(n->keys.begin(), n->keys.end(), key) - n->keys.begin());
    if (i < (int)n->keys.size() && n->keys[i] == key) {
        out_value = n->values[i];
        return true;
    }
    return false;
}

// Build a fixed example tree so we can study its shape. Layout (order 4):
//
//                      root: [ 9 | 20 | 30 ]
//                       child0 child1 child2 child3
//                          |      |      |      |
//              leaf[1 4]  leaf[9 10 11]  leaf[20 25]  leaf[30 40 55]
//
//   child0 covers keys < 9, child1 covers 9..19, child2 covers 20..29,
//   child3 covers 30 and up. The leaves are also chained left to right:
//   [1 4] -> [9 10 11] -> [20 25] -> [30 40 55]
Node* build_example() {
    Node* l1 = new Node(true); l1->keys = {1, 4};       l1->values = {"apple", "date"};
    Node* l2 = new Node(true); l2->keys = {9, 10, 11};  l2->values = {"iris", "jade", "kiwi"};
    Node* l3 = new Node(true); l3->keys = {20, 25};     l3->values = {"tulip", "yam"};
    Node* l4 = new Node(true); l4->keys = {30, 40, 55}; l4->values = {"teak", "fern", "zinnia"};
    l1->next = l2; l2->next = l3; l3->next = l4;         // the leaf chain

    Node* root = new Node(false);
    root->keys = {9, 20, 30};                            // three signposts, four children
    root->children = {l1, l2, l3, l4};
    return root;
}

void print_tree(Node* root) {
    // Breadth-first, one line per level, to show the shape.
    std::vector<Node*> level = {root};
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

void print_leaf_chain(Node* root) {
    Node* n = root;
    while (!n->leaf) n = n->children.front();  // walk down the left spine to the first leaf
    std::cout << "  leaf chain: ";
    while (n) {
        std::cout << "[";
        for (size_t i = 0; i < n->keys.size(); ++i) {
            std::cout << n->keys[i] << ":" << n->values[i];
            if (i + 1 < n->keys.size()) std::cout << " ";
        }
        std::cout << "]";
        n = n->next;
        if (n) std::cout << " -> ";
    }
    std::cout << "\n";
}

void destroy(Node* n) {
    if (!n->leaf) for (Node* c : n->children) destroy(c);
    delete n;
}

int main() {
    Node* root = build_example();

    std::cout << "A B+ tree of order 4 (each node holds at most 3 keys):\n\n";
    print_tree(root);
    std::cout << "\nInternal keys are SIGNPOSTS, not data. Every real value lives in a leaf,\n"
                 "and the leaves are linked left to right:\n\n";
    print_leaf_chain(root);

    std::cout << "\nSearching (descend from the root, then binary-search the leaf):\n";
    for (int key : {10, 25, 4, 55, 7, 100}) {
        std::string v;
        bool found = search(root, key, v);
        std::cout << "  search(" << key << ") -> "
                  << (found ? ("found \"" + v + "\"") : std::string("not present")) << "\n";
    }

    std::cout << "\nNotice search(7) and search(100) fail cleanly: 7 would belong in the\n"
                 "leaf [9 10 11] but is not there, and 100 routes to the rightmost leaf\n"
                 "[30 40 55] and is not there either. Every search touches exactly one\n"
                 "leaf, after a walk whose length is the tree's height.\n";

    destroy(root);
    return 0;
}
