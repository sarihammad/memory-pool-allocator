#include "../include/memory_pool.hpp"
#include "../include/stl_allocator.hpp"
#include <iostream>
#include <string>
#include <vector>
#include <list>
#include <map>

using namespace hft;

// ============================================================================
// Example 1: Basic Usage
// ============================================================================

void example_basic_usage() {
    std::cout << "Example 1: Basic Thread-Local Pool Usage\n";
    std::cout << "==========================================\n";
    
    // Get thread-local pool
    auto& pool = get_thread_pool();
    
    // Allocate memory
    void* p1 = pool.allocate(256);
    void* p2 = pool.allocate(512);
    
    std::cout << "Allocated 256 bytes at: " << p1 << "\n";
    std::cout << "Allocated 512 bytes at: " << p2 << "\n";
    
    // Use the memory
    int* data = static_cast<int*>(p1);
    for (int i = 0; i < 64; ++i) {
        data[i] = i * i;
    }
    
    std::cout << "Data[10] = " << data[10] << "\n";
    
    // Deallocate
    pool.deallocate(p1, 256);
    pool.deallocate(p2, 512);
    
    // Get statistics
    auto stats = pool.get_stats();
    std::cout << "\nPool Statistics:\n";
    std::cout << "  Total Allocated: " << stats.total_allocated << " bytes\n";
    std::cout << "  Total Capacity:  " << stats.total_capacity << " bytes\n";
    std::cout << "  Peak Usage:      " << stats.peak_usage << " bytes\n";
    
    std::cout << "\n";
}

// ============================================================================
// Example 2: STL Container with Custom Allocator
// ============================================================================

void example_stl_containers() {
    std::cout << "Example 2: STL Containers with Pool Allocator\n";
    std::cout << "==============================================\n";
    
    // Vector with pool allocator
    std::vector<int, FastPoolAllocator<int>> vec;
    
    std::cout << "Adding elements to vector...\n";
    for (int i = 0; i < 10; ++i) {
        vec.push_back(i * 10);
    }
    
    std::cout << "Vector contents: ";
    for (int v : vec) {
        std::cout << v << " ";
    }
    std::cout << "\n";
    
    // List with pool allocator
    std::list<std::string, FastPoolAllocator<std::string>> lst;
    
    lst.push_back("Hello");
    lst.push_back("from");
    lst.push_back("custom");
    lst.push_back("allocator");
    
    std::cout << "List contents: ";
    for (const auto& s : lst) {
        std::cout << s << " ";
    }
    std::cout << "\n";
    
    // Map with pool allocator
    using MapAlloc = FastPoolAllocator<std::pair<const std::string, int>>;
    std::map<std::string, int, std::less<std::string>, MapAlloc> map;
    
    map["one"] = 1;
    map["two"] = 2;
    map["three"] = 3;
    
    std::cout << "Map contents:\n";
    for (const auto& [key, value] : map) {
        std::cout << "  " << key << " -> " << value << "\n";
    }
    
    std::cout << "\n";
}

// ============================================================================
// Example 3: Linear Allocator for Temporary Allocations
// ============================================================================

void example_linear_allocator() {
    std::cout << "Example 3: Linear Allocator for Temporary Work\n";
    std::cout << "===============================================\n";
    
    // Create a linear allocator (bump allocator)
    LinearAllocator arena(1024 * 1024);  // 1 MB arena
    
    std::cout << "Arena capacity: " << arena.capacity() << " bytes\n";
    
    // Allocate some temporary objects
    void* temp1 = arena.allocate(128);
    void* temp2 = arena.allocate(256);
    void* temp3 = arena.allocate(512);
    
    std::cout << "Allocated 3 temporary blocks\n";
    std::cout << "Arena usage: " << arena.bytes_allocated() << " bytes\n";
    
    // Use placement new to construct objects
    struct TempData {
        int values[32];
        TempData() {
            for (int i = 0; i < 32; ++i) values[i] = i;
        }
    };
    
    void* mem = arena.allocate(sizeof(TempData), alignof(TempData));
    TempData* obj = construct_at<TempData>(mem);
    
    std::cout << "Constructed object, values[10] = " << obj->values[10] << "\n";
    
    // Reset arena - frees everything at once!
    std::cout << "Resetting arena...\n";
    arena.reset();
    std::cout << "Arena usage after reset: " << arena.bytes_allocated() << " bytes\n";
    
    std::cout << "\n";
}

// ============================================================================
// Example 4: Arena Allocator with STL
// ============================================================================

void example_arena_allocator() {
    std::cout << "Example 4: Arena Allocator with STL Containers\n";
    std::cout << "===============================================\n";
    
    // Create an arena
    LinearAllocator arena(64 * 1024);  // 64 KB
    
    // Create vector using this specific arena
    auto vec = make_arena_vector<double>(arena);
    
    std::cout << "Filling vector with data...\n";
    for (int i = 0; i < 100; ++i) {
        vec.push_back(i * 3.14159);
    }
    
    std::cout << "Vector size: " << vec.size() << "\n";
    std::cout << "Arena usage: " << arena.bytes_allocated() << " bytes\n";
    std::cout << "Peak usage:  " << arena.peak_usage() << " bytes\n";
    
    // Another vector in the same arena
    auto vec2 = make_arena_vector<int>(arena);
    for (int i = 0; i < 50; ++i) {
        vec2.push_back(i * i);
    }
    
    std::cout << "\nSecond vector size: " << vec2.size() << "\n";
    std::cout << "Total arena usage: " << arena.bytes_allocated() << " bytes\n";
    
    std::cout << "\n";
}

// ============================================================================
// Example 5: Scoped Arena for RAII
// ============================================================================

void example_scoped_arena() {
    std::cout << "Example 5: Scoped Arena (RAII)\n";
    std::cout << "===============================\n";
    
    LinearAllocator arena(1024 * 1024);
    
    std::cout << "Initial arena usage: " << arena.bytes_allocated() << " bytes\n";
    
    {
        ScopedArena scope(arena);
        
        std::cout << "Inside scope, allocating...\n";
        void* p1 = arena.allocate(1024);
        void* p2 = arena.allocate(2048);
        void* p3 = arena.allocate(4096);
        
        (void)p1; (void)p2; (void)p3;
        
        std::cout << "Arena usage in scope: " << arena.bytes_allocated() << " bytes\n";
        
        // Scope ends here - arena is automatically reset
    }
    
    std::cout << "After scope exit: " << arena.bytes_allocated() << " bytes\n";
    
    std::cout << "\n";
}

// ============================================================================
// Example 6: HFT Order Book Simulation
// ============================================================================

struct Order {
    uint64_t id;
    double price;
    uint32_t quantity;
    char side;  // 'B' or 'S'
    
    Order(uint64_t id_, double price_, uint32_t qty_, char side_)
        : id(id_), price(price_), quantity(qty_), side(side_) {}
};

void example_hft_order_book() {
    std::cout << "Example 6: HFT Order Book Simulation\n";
    std::cout << "=====================================\n";
    
    // Use pool allocator for order book to eliminate malloc latency
    using OrderList = std::vector<Order, FastPoolAllocator<Order>>;
    
    OrderList buy_orders;
    OrderList sell_orders;
    
    std::cout << "Processing 1000 orders...\n";
    
    for (uint64_t i = 0; i < 1000; ++i) {
        if (i % 2 == 0) {
            buy_orders.emplace_back(i, 100.0 + i * 0.01, 100, 'B');
        } else {
            sell_orders.emplace_back(i, 100.0 + i * 0.01, 100, 'S');
        }
    }
    
    std::cout << "Buy orders:  " << buy_orders.size() << "\n";
    std::cout << "Sell orders: " << sell_orders.size() << "\n";
    
    // No malloc/free calls in hot path!
    std::cout << "All allocations from thread-local pool - zero lock contention!\n";
    
    std::cout << "\n";
}

// ============================================================================
// Example 7: Custom Data Structure with Placement New
// ============================================================================

struct TreeNode {
    int value;
    TreeNode* left;
    TreeNode* right;
    
    TreeNode(int v) : value(v), left(nullptr), right(nullptr) {}
};

void example_placement_new() {
    std::cout << "Example 7: Custom Tree with Placement New\n";
    std::cout << "==========================================\n";
    
    LinearAllocator arena(4096);
    
    // Allocate and construct nodes using placement new
    auto make_node = [&arena](int value) -> TreeNode* {
        void* mem = arena.allocate(sizeof(TreeNode), alignof(TreeNode));
        return construct_at<TreeNode>(mem, value);
    };
    
    TreeNode* root = make_node(50);
    root->left = make_node(30);
    root->right = make_node(70);
    root->left->left = make_node(20);
    root->left->right = make_node(40);
    
    std::cout << "Built binary tree with 5 nodes\n";
    std::cout << "Root value: " << root->value << "\n";
    std::cout << "Left child: " << root->left->value << "\n";
    std::cout << "Right child: " << root->right->value << "\n";
    std::cout << "Arena usage: " << arena.bytes_allocated() << " bytes\n";
    
    // Destroy nodes manually (in real code)
    destroy_at(root->left->right);
    destroy_at(root->left->left);
    destroy_at(root->right);
    destroy_at(root->left);
    destroy_at(root);
    
    std::cout << "\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "===========================================\n";
    std::cout << "Memory Pool Allocator - Usage Examples\n";
    std::cout << "===========================================\n\n";
    
    example_basic_usage();
    example_stl_containers();
    example_linear_allocator();
    example_arena_allocator();
    example_scoped_arena();
    example_hft_order_book();
    example_placement_new();
    
    std::cout << "===========================================\n";
    std::cout << "All examples completed!\n";
    std::cout << "===========================================\n";
    
    return 0;
}
