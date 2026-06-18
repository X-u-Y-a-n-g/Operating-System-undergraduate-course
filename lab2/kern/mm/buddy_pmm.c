#include <pmm.h>
#include <list.h>
#include <string.h>
#include <buddy_pmm.h>
#include <stdio.h>

static struct buddy_zone buddy_zone;    // 全局伙伴系统管理结构

// 计算最小的满足条件的2的幂次
static size_t order_size(size_t size) {
    if (size == 0) return 0;
    size_t order = 0;
    size_t temp = 1;
    while (temp < size) {   // 找到最小的2的幂次 >= size
        temp <<= 1;     // 左移1位，相当于乘以2
        order++;    // 阶数增加
    }
    return order;
}

// 获取页面在buddy系统中的索引
static size_t page_index(struct Page *page) {
    return page - buddy_zone.base;      // 计算页面相对于基地址的偏移
}

// 通过索引获取页面
static struct Page *index_page(size_t index) {
    return buddy_zone.base + index;     // 基地址加上索引得到页面指针
}

// 计算伙伴页面的索引
static size_t buddy_index(size_t index, size_t order) {
    return index ^ (1 << order);    // 使用异或运算计算伙伴索引
}

// 初始化buddy系统
static void buddy_init(void) {
    for (int i = 0; i < MAX_ORDER; i++) {
        list_init(&buddy_zone.free_list[i]);    // 初始化每个阶数的空闲链表
        buddy_zone.nr_free[i] = 0;      // 每个阶数的空闲块数清零
    }
    buddy_zone.base = NULL;     // 基地址初始化为NULL
    buddy_zone.total_pages = 0;     // 总页面数清零
}

// 初始化内存映射
static void buddy_init_memmap(struct Page *base, size_t n) {
    assert(n > 0);
    buddy_zone.base = base;     // 设置内存区域基地址
    buddy_zone.total_pages = n;     // 设置总页面数
    
    // 初始化所有页面
    struct Page *p = base;
    for (; p != base + n; p++) {
        assert(PageReserved(p));    // 确保页面是保留状态
        p->flags = 0;   // 清除页面标志
        p->property = 0;    // 页面属性清零
        set_page_ref(p, 0);     // 引用计数设为0
    }
    
    // 将整个内存区域按最大可能的块大小加入到相应的空闲链表中
    size_t current_pages = n;   // 当前剩余页面数
    size_t current_index = 0;   // 当前处理的页面索引
    
    while (current_pages > 0) {
        // 找到当前可以分配的最大阶数
        size_t order = 0;
        
        // 找到最大的order，满足：
        // 1. 2^order <= current_pages (不超过剩余页面数)
        // 2. current_index能被2^order整除 (对齐要求)
        // 3. order < MAX_ORDER (不超过最大阶数)
        while (order < MAX_ORDER - 1 && 
               (1 << (order + 1)) <= current_pages && 
               (current_index & ((1 << (order + 1)) - 1)) == 0) {
            order++;
        }
        
        size_t block_size = 1 << order;
        
        // 将这个块加入到对应阶数的空闲链表
        struct Page *block_page = index_page(current_index);
        block_page->property = order;   // 设置块的阶数
        SetPageProperty(block_page);    // 标记页面为属性页面
        list_add(&buddy_zone.free_list[order], &block_page->page_link);     // 加入链表
        buddy_zone.nr_free[order]++;    // 增加对应阶数的空闲块计数
        
        current_pages -= block_size;    // 减少剩余页面数
        current_index += block_size;    // 增加当前索引
    }
}

// 分配页面
static struct Page *buddy_alloc_pages(size_t n) {
    assert(n > 0);
    
    size_t order = order_size(n);   // 计算需要的阶数
    if (order >= MAX_ORDER) {
        return NULL;    // 超过最大阶数，无法分配
    }
    
    // 寻找合适的空闲块
    size_t current_order = order;
    while (current_order < MAX_ORDER && list_empty(&buddy_zone.free_list[current_order])) {
        current_order++;    // 在当前阶数没有空闲块时，尝试更高阶数
    }
    
    if (current_order >= MAX_ORDER) {
        return NULL;  // 没有足够的内存
    }
    
    // 取出一个空闲块
    list_entry_t *le = list_next(&buddy_zone.free_list[current_order]);     // 获取链表第一个元素
    struct Page *page = le2page(le, page_link);     // 转换为页面结构
    list_del(le);   // 从链表中删除
    buddy_zone.nr_free[current_order]--;    // 减少空闲块计数
    ClearPageProperty(page);    // 清除页面属性标记
    
    // 如果块太大，需要分裂
    while (current_order > order) {
        current_order--;
        size_t buddy_idx = page_index(page) + (1 << current_order);     // 计算伙伴索引
        struct Page *buddy_page = index_page(buddy_idx);    // 获取伙伴页面
        
        buddy_page->property = current_order;   // 设置伙伴页面的阶数
        SetPageProperty(buddy_page);    // 标记伙伴页面
        list_add(&buddy_zone.free_list[current_order], &buddy_page->page_link);     // 加入链表
        buddy_zone.nr_free[current_order]++;    // 增加空闲块计数
    }
    
    page->property = order;     // 设置最终分配的阶数
    return page;
}

// 释放页面
static void buddy_free_pages(struct Page *base, size_t n) {
    assert(n > 0);
    
    size_t order = order_size(n);
    if (order >= MAX_ORDER) {
        return;
    }
    
    // 重置页面状态
    struct Page *p = base;
    for (; p != base + (1 << order); p++) {
        assert(!PageReserved(p) && !PageProperty(p));
        p->flags = 0;
        set_page_ref(p, 0);
    }
    
    size_t index = page_index(base);
    
    // 尝试与伙伴块合并
    while (order < MAX_ORDER - 1) {
        size_t buddy_idx = buddy_index(index, order);
        
        // 检查伙伴块是否存在且空闲
        if (buddy_idx >= buddy_zone.total_pages) {
            break;
        }
        
        struct Page *buddy_page = index_page(buddy_idx);
        if (!PageProperty(buddy_page) || buddy_page->property != order) {
            break;  // 伙伴页面不存在或不空闲
        }
        
        // 找到伙伴块，从空闲链表中移除
        list_del(&buddy_page->page_link);
        buddy_zone.nr_free[order]--;
        ClearPageProperty(buddy_page);
        
        // 合并块，确保使用较小的索引作为起始地址
        if (buddy_idx < index) {
            base = buddy_page;
            index = buddy_idx;
        }
        order++;
    }
    
    // 将合并后的块加入到相应的空闲链表
    base->property = order;
    SetPageProperty(base);
    list_add(&buddy_zone.free_list[order], &base->page_link);
    buddy_zone.nr_free[order]++;
}

// 获取空闲页面数
static size_t buddy_nr_free_pages(void) {
    size_t total = 0;
    for (int i = 0; i < MAX_ORDER; i++) {
        total += buddy_zone.nr_free[i] * (1 << i);
    }
    return total;
}

// 检查函数
static void buddy_check(void) {
    cprintf("=== Buddy System Test Start ===\n");
    cprintf("MAX_ORDER = %d, max allocation = %d pages\n", MAX_ORDER, 1 << (MAX_ORDER - 1));
    
    // 记录初始状态
    size_t initial_free = nr_free_pages();
    cprintf("Initial free pages: %d\n", initial_free);
    
    // 打印初始状态
    cprintf("Initial free blocks:\n");
    for (int i = 0; i < MAX_ORDER; i++) {
        if (buddy_zone.nr_free[i] > 0) {
            cprintf("  Order %d: %d blocks (%d pages total)\n", 
                   i, buddy_zone.nr_free[i], buddy_zone.nr_free[i] * (1 << i));
        }
    }
    
    // 测试1: 基本分配和释放
    cprintf("\n--- Test 1: Basic allocation ---\n");
    struct Page *p1 = alloc_page();
    assert(p1 != NULL);
    cprintf("✓ Single page allocation successful\n");
    
    struct Page *p2 = alloc_page();
    assert(p2 != NULL);
    assert(p1 != p2);
    cprintf("✓ Second page allocation successful\n");
    
    free_page(p1);
    free_page(p2);
    assert(nr_free_pages() == initial_free);
    cprintf("✓ Pages freed correctly\n");
    
    // 测试2: 2的幂次分配
    cprintf("\n--- Test 2: Power-of-2 allocation ---\n");
    struct Page *p4 = alloc_pages(4);
    assert(p4 != NULL);
    cprintf("✓ 4-page allocation successful\n");
    
    struct Page *p8 = alloc_pages(8);
    assert(p8 != NULL);
    cprintf("✓ 8-page allocation successful\n");
    
    free_pages(p4, 4);
    free_pages(p8, 8);
    assert(nr_free_pages() == initial_free);
    cprintf("✓ Large blocks freed correctly\n");
    
    // 测试3: 非2的幂次分配
    cprintf("\n--- Test 3: Non-power-of-2 allocation ---\n");
    struct Page *p3 = alloc_pages(3);  // 应该分配4页
    assert(p3->property == 2);
    cprintf("✓ 3-page allocation (rounded to 4) successful\n");
    
    struct Page *p5 = alloc_pages(5);  // 应该分配8页
    assert(p5->property == 3);
    cprintf("✓ 5-page allocation (rounded to 8) successful\n");
    
    free_pages(p3, 3);
    free_pages(p5, 5);
    assert(nr_free_pages() == initial_free);
    cprintf("✓ Non-power-of-2 blocks freed correctly\n");
    
    // 测试5: 边界测试
    cprintf("\n--- Test 4: Boundary conditions ---\n");
    
    // 测试最大合法分配
    size_t max_pages = 1 << (MAX_ORDER - 1);
    struct Page *max_alloc = alloc_pages(max_pages);
    if (max_alloc != NULL) {
        cprintf("✓ Max allocation (%d pages) successful\n", max_pages);
        free_pages(max_alloc, max_pages);
        assert(nr_free_pages() == initial_free);
    } else {
        cprintf("! Max allocation failed (memory may be fragmented)\n");
    }
    
    // 测试过大分配
    struct Page *huge = alloc_pages(max_pages + 1);
    assert(huge == NULL);
    cprintf("✓ Oversized allocation correctly rejected\n");
    
    // 测试0页分配
    // struct Page *zero = alloc_pages(0);  // 这会触发assert
    
    // 测试6: 压力测试
    cprintf("\n--- Test 5: Stress test ---\n");
    
    #define MAX_ALLOCS 20
    struct Page *allocs[MAX_ALLOCS];
    size_t alloc_sizes[MAX_ALLOCS];
    int alloc_count = 0;
    
    // 分配不同大小的块
    for (int i = 0; i < MAX_ALLOCS && alloc_count < MAX_ALLOCS; i++) {
        size_t size = 1 << (i % 4);  // 1, 2, 4, 8 页
        allocs[alloc_count] = alloc_pages(size);
        if (allocs[alloc_count] != NULL) {
            alloc_sizes[alloc_count] = size;
            alloc_count++;
        } else {
            break;  // 内存耗尽
        }
    }
    
    cprintf("✓ Allocated %d blocks in stress test\n", alloc_count);
    
    // 释放所有分配的块
    for (int i = 0; i < alloc_count; i++) {
        free_pages(allocs[i], alloc_sizes[i]);
    }
    
    assert(nr_free_pages() == initial_free);
    cprintf("✓ Stress test passed, all memory recovered\n");
    
    // 测试7: 伙伴分裂合并测试
    cprintf("\n--- Test 6: Block splitting test and Buddy merge test ---\n");
    cprintf("\nInit state check:\n");
        for (int i = 0; i < MAX_ORDER; i++) {  
            if (buddy_zone.nr_free[i] > 0) {
                cprintf("  Order %d: %d blocks (%d pages)\n", 
                   i, buddy_zone.nr_free[i], buddy_zone.nr_free[i] * (1 << i));
            }
        }
    // 现在分配两个2页，它们是伙伴
    struct Page *buddy2 = alloc_pages(2);
    cprintf("\nAlloc 2 state check:\n");
        for (int i = 0; i < MAX_ORDER; i++) {  
            if (buddy_zone.nr_free[i] > 0) {
                cprintf("  Order %d: %d blocks (%d pages)\n", 
                   i, buddy_zone.nr_free[i], buddy_zone.nr_free[i] * (1 << i));
            }
        }
    struct Page *buddy3 = alloc_pages(2);
    cprintf("\nAlloc 2 state check:\n");
        for (int i = 0; i < MAX_ORDER; i++) {  
            if (buddy_zone.nr_free[i] > 0) {
                cprintf("  Order %d: %d blocks (%d pages)\n", 
                   i, buddy_zone.nr_free[i], buddy_zone.nr_free[i] * (1 << i));
            }
        }    
    if (buddy2 != NULL && buddy3 != NULL) {
        size_t idx2 = page_index(buddy2);
        size_t idx3 = page_index(buddy3);
        cprintf("Allocated pages at indices  %d and %d\n", idx2,idx3);
            
        // 释放并测试合并
        free_pages(buddy2, 2);
        free_pages(buddy3, 2);
        cprintf("\nNow state check:\n");
        for (int i = 0; i < MAX_ORDER; i++) {  
            if (buddy_zone.nr_free[i] > 0) {
                cprintf("  Order %d: %d blocks (%d pages)\n", 
                   i, buddy_zone.nr_free[i], buddy_zone.nr_free[i] * (1 << i));
            }
        }
        assert(nr_free_pages() == initial_free);
        cprintf("✓ Buddy merge test completed\n");
    }
    
    
    
    // 最终状态检查
    cprintf("\nFinal state check:\n");
    for (int i = 0; i < MAX_ORDER; i++) {  
        if (buddy_zone.nr_free[i] > 0) {
            cprintf("  Order %d: %d blocks (%d pages)\n", 
                   i, buddy_zone.nr_free[i], buddy_zone.nr_free[i] * (1 << i));
        }
    }
    
    cprintf("\n=== All Buddy System Tests Passed! ===\n");
}

const struct pmm_manager buddy_pmm_manager = {
    .name = "buddy_pmm_manager",
    .init = buddy_init,
    .init_memmap = buddy_init_memmap,
    .alloc_pages = buddy_alloc_pages,
    .free_pages = buddy_free_pages,
    .nr_free_pages = buddy_nr_free_pages,
    .check = buddy_check,
};