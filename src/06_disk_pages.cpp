// =============================================================================
// 06_disk_pages.cpp
//
// Why B+ trees are shaped the way they are: ONE NODE FILLS ONE DISK PAGE.
//
// Everything so far treated the tree as an in-memory structure. The reason the
// B+ tree exists, though, is DISK. Databases hold far more data than fits in RAM,
// so the index lives on disk and is read a page at a time. A "page" (or "block")
// is the fixed-size unit the database reads and writes, commonly 4 KB, 8 KB, or
// 16 KB (PostgreSQL uses 8 KB, MySQL/InnoDB uses 16 KB by default).
//
// The single most important cost in a disk-based index is the NUMBER OF PAGES a
// lookup must read, because a page read (especially on a spinning disk, but also
// on an SSD relative to memory) is enormously slower than any in-memory work. So
// the design goal is: make the tree as SHALLOW as possible, because the height is
// exactly the number of pages a lookup touches.
//
// The lever is FANOUT: how many children an internal node has. If each node fills
// one page and a page holds hundreds of (key, child-pointer) pairs, then the
// fanout is in the hundreds, and even billions of keys fit in a tree only three
// or four levels tall. That is why B+ tree nodes are big and the tree is wide and
// flat, the opposite of a binary tree.
//
// This file (1) serializes a node to a fixed-size page and reads it back to make
// the layout concrete, and (2) computes fanout and resulting tree height for
// realistic page and key sizes, so you can see the shallowness for yourself.
//
// Build and run:
//   g++ -std=c++17 -O2 -o bin/06_disk_pages src/06_disk_pages.cpp
//   ./bin/06_disk_pages
// =============================================================================

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static constexpr std::size_t PAGE_SIZE = 4096; // 4 KB page for this demo

// ---- A minimal on-disk INTERNAL node page ----
// Layout inside the 4096-byte page:
//   [ type    : 1 byte  ]  0 = internal, 1 = leaf
//   [ nkeys   : 2 bytes ]  how many keys follow
//   [ keys    : nkeys * 8 bytes ]      (int64 keys)
//   [ childids: (nkeys+1) * 4 bytes ]  (uint32 page ids of children)
//   [ padding : up to PAGE_SIZE ]
// Real engines pack more (a leaf stores values or row pointers, plus a "next leaf"
// page id), but this captures the essential idea: a node is just bytes in a page.

struct InternalPage {
    std::vector<int64_t> keys;
    std::vector<uint32_t> child_ids;
};

static void put_bytes(char* p, const void* src, std::size_t n) { std::memcpy(p, src, n); }
static void get_bytes(const char* p, void* dst, std::size_t n) { std::memcpy(dst, p, n); }

void serialize(const InternalPage& node, char page[PAGE_SIZE]) {
    std::memset(page, 0, PAGE_SIZE);
    std::size_t off = 0;
    page[off] = 0; off += 1;                                   // type = internal
    uint16_t nkeys = (uint16_t)node.keys.size();
    put_bytes(page + off, &nkeys, 2); off += 2;
    for (int64_t k : node.keys) { put_bytes(page + off, &k, 8); off += 8; }
    for (uint32_t c : node.child_ids) { put_bytes(page + off, &c, 4); off += 4; }
}

InternalPage deserialize(const char page[PAGE_SIZE]) {
    InternalPage node;
    std::size_t off = 1;                                       // skip type byte
    uint16_t nkeys = 0;
    get_bytes(page + off, &nkeys, 2); off += 2;
    node.keys.resize(nkeys);
    for (int i = 0; i < nkeys; ++i) { get_bytes(page + off, &node.keys[i], 8); off += 8; }
    node.child_ids.resize(nkeys + 1);
    for (int i = 0; i < nkeys + 1; ++i) { get_bytes(page + off, &node.child_ids[i], 4); off += 4; }
    return node;
}

// How many keys fit in one internal page: each key is 8 bytes and each key adds
// one more child pointer of 4 bytes, plus the fixed 3-byte header and one extra
// child pointer. Solve 3 + (k+1)*4 + k*8 <= PAGE_SIZE.
std::size_t max_keys_per_page(std::size_t page_size, std::size_t key_bytes, std::size_t ptr_bytes) {
    // header (3) + (k+1)*ptr + k*key <= page  ->  k <= (page - 3 - ptr) / (key + ptr)
    if (page_size < 3 + ptr_bytes) return 0;
    return (page_size - 3 - ptr_bytes) / (key_bytes + ptr_bytes);
}

int main() {
    // ---- Part 1: round-trip a node through a real page on disk ----
    InternalPage node;
    node.keys = {100, 250, 400, 900};
    node.child_ids = {10, 11, 12, 13, 14};   // one more child than keys

    char page[PAGE_SIZE];
    serialize(node, page);

    const std::string path = "node_page.bin";
    { std::ofstream out(path, std::ios::binary); out.write(page, PAGE_SIZE); }

    char read_back[PAGE_SIZE];
    { std::ifstream in(path, std::ios::binary); in.read(read_back, PAGE_SIZE); }
    InternalPage restored = deserialize(read_back);

    std::cout << "Wrote a 4096-byte node page to disk and read it back.\n";
    std::cout << "  keys:     "; for (int64_t k : restored.keys) std::cout << k << " "; std::cout << "\n";
    std::cout << "  children: "; for (uint32_t c : restored.child_ids) std::cout << c << " "; std::cout << "\n";
    bool ok = (restored.keys == node.keys && restored.child_ids == node.child_ids);
    std::cout << "  round-trip correct: " << (ok ? "yes" : "no") << "\n";
    std::remove(path.c_str());

    // ---- Part 2: fanout and tree height for realistic sizes ----
    std::cout << "\nFanout and tree height (how many page reads a lookup costs):\n\n";
    std::cout << "  page    key    fanout    height for 1e6    height for 1e9\n";
    std::cout << "  ----    ---    ------    --------------    --------------\n";
    struct Cfg { std::size_t page, key; };
    for (Cfg c : {Cfg{4096, 8}, Cfg{8192, 8}, Cfg{16384, 8}, Cfg{8192, 16}, Cfg{16384, 32}}) {
        std::size_t maxk = max_keys_per_page(c.page, c.key, 4);
        std::size_t fanout = maxk + 1;                       // children = keys + 1
        auto height_for = [&](double n) {
            // A tree of fanout f holds about f^h keys in its leaves; height ~ log_f(n).
            return (int)std::ceil(std::log(n) / std::log((double)fanout));
        };
        std::cout << "  " << c.page << "   " << c.key
                  << "     " << fanout
                  << "         " << height_for(1e6)
                  << "                 " << height_for(1e9) << "\n";
    }

    std::cout << "\nRead that table again and let it sink in: with an 8 KB page and 8-byte\n"
                 "keys, one internal node points to roughly 680 children, so a BILLION\n"
                 "keys fit in a tree about 4 levels deep. A point lookup reads at most 4\n"
                 "pages. That is the whole reason databases are built on B+ trees: the\n"
                 "index is shallow, so queries are cheap in the currency that matters,\n"
                 "which is page reads, not comparisons.\n";

    std::cout << "\nThis also explains the leaf chain from doc 04 in disk terms: a leaf page\n"
                 "stores the id of the next leaf page, so a range scan reads one leaf page\n"
                 "after another sequentially, the cheapest possible disk access pattern.\n";
    return 0;
}
