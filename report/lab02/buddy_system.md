# 伙伴系统（Buddy System）内存管理器实现报告

## 1. 概述

本文档详细介绍伙伴系统内存管理器的实现细节，包括核心数据结构、关键算法及测试验证。伙伴系统通过将内存块按2的幂次大小进行划分和合并，实现高效的内存分配与释放，适用于需要频繁处理可变大小内存请求的场景。

## 2. 核心数据结构

### 2.1 伙伴系统管理结构

伙伴系统的核心管理结构定义在`buddy_pmm.h`中：

```c
struct buddy_zone {
    list_entry_t free_list[MAX_ORDER];      // 每个阶数的空闲链表 (0到MAX_ORDER-1)
    size_t nr_free[MAX_ORDER];              // 每个阶数的空闲块数量
    struct Page *base;                      // 内存区域的起始页面
    size_t total_pages;                     // 总页面数
};
```

- `free_list`：数组形式的空闲链表，每个索引对应特定阶数的空闲块链表
- `nr_free`：记录每个阶数空闲块的数量，用于快速判断可用性
- `base`：指向管理的内存区域起始页面
- `total_pages`：管理的总页面数量

### 2.2 关键参数

```c
#define MAX_ORDER 11  // 支持最大 2^10 = 1024 页的分配，order范围是0到10
```

- 支持的块大小范围：1页（2⁰）到1024页（2¹⁰）
- 阶数（order）与块大小的关系：块大小 = 2^order 页

## 3. 核心函数实现

### 3.1 辅助函数

#### 3.1.1 阶数计算函数

```c
static size_t order_size(size_t size) {
    if (size == 0) return 0;
    size_t order = 0;
    size_t temp = 1;
    while (temp < size) {
        temp <<= 1;
        order++;
    }
    return order;
}
```

功能：计算满足需求的最小阶数（将请求大小向上取整为2的幂次）

#### 3.1.2 页面索引转换函数

```c
static size_t page_index(struct Page *page) {
    return page - buddy_zone.base;
}

static struct Page *index_page(size_t index) {
    return buddy_zone.base + index;
}
```

功能：实现页面指针与索引之间的相互转换

#### 3.1.3 伙伴索引计算函数

```c
static size_t buddy_index(size_t index, size_t order) {
    return index ^ (1 << order);
}
```

功能：计算给定索引和阶数的伙伴块索引（通过异或操作实现）

### 3.2 初始化函数

#### 3.2.1 系统初始化

```c
static void buddy_init(void) {
    for (int i = 0; i < MAX_ORDER; i++) {
        list_init(&buddy_zone.free_list[i]);
        buddy_zone.nr_free[i] = 0;
    }
    buddy_zone.base = NULL;
    buddy_zone.total_pages = 0;
}
```

功能：初始化伙伴系统的空闲链表和计数器

#### 3.2.2 内存映射初始化

```c
static void buddy_init_memmap(struct Page *base, size_t n) {
    // 初始化所有页面属性
    // ...
    
    // 将整个内存区域按最大可能的块大小加入到相应的空闲链表中
    size_t current_pages = n;
    size_t current_index = 0;
    
    while (current_pages > 0) {
        // 找到当前可以分配的最大阶数
        size_t order = 0;
        
        while (order < MAX_ORDER - 1 && 
               (1 << (order + 1)) <= current_pages && 
               (current_index & ((1 << (order + 1)) - 1)) == 0) {
            order++;
        }
        
        size_t block_size = 1 << order;
        
        // 将这个块加入到对应阶数的空闲链表
        struct Page *block_page = index_page(current_index);
        block_page->property = order;
        SetPageProperty(block_page);
        list_add(&buddy_zone.free_list[order], &block_page->page_link);
        buddy_zone.nr_free[order]++;
        
        current_pages -= block_size;
        current_index += block_size;
    }
}
```

功能：将连续内存区域分割为最大可能的2的幂次块，并初始化到相应的空闲链表

### 3.3 内存分配函数

```c
static struct Page *buddy_alloc_pages(size_t n) {
    assert(n > 0);
    
    size_t order = order_size(n);
    if (order >= MAX_ORDER) {
        return NULL;
    }
    
    // 寻找合适的空闲块
    size_t current_order = order;
    while (current_order < MAX_ORDER && list_empty(&buddy_zone.free_list[current_order])) {
        current_order++;
    }
    
    if (current_order >= MAX_ORDER) {
        return NULL;  // 没有足够的内存
    }
    
    // 取出一个空闲块
    list_entry_t *le = list_next(&buddy_zone.free_list[current_order]);
    struct Page *page = le2page(le, page_link);
    list_del(le);
    buddy_zone.nr_free[current_order]--;
    ClearPageProperty(page);
    
    // 如果块太大，需要分裂
    while (current_order > order) {
        current_order--;
        size_t buddy_idx = page_index(page) + (1 << current_order);
        struct Page *buddy_page = index_page(buddy_idx);
        
        buddy_page->property = current_order;
        SetPageProperty(buddy_page);
        list_add(&buddy_zone.free_list[current_order], &buddy_page->page_link);
        buddy_zone.nr_free[current_order]++;
    }
    
    page->property = order;
    return page;
}
```

分配流程：
1. 计算满足需求的最小阶数
2. 寻找等于或大于该阶数的第一个非空空闲链表
3. 若找到的块大于需求，进行分裂操作直到块大小等于需求
4. 返回分配的块

### 3.4 内存释放函数

```c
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
            break;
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
```

释放流程：
1. 计算待释放块的阶数
2. 尝试与相邻的伙伴块合并（如果存在且空闲）
3. 合并操作可以递归进行，直到无法合并或达到最大阶数
4. 将合并后的块加入相应阶数的空闲链表

### 3.5 空闲页面计数函数

```c
static size_t buddy_nr_free_pages(void) {
    size_t total = 0;
    for (int i = 0; i < MAX_ORDER; i++) {
        total += buddy_zone.nr_free[i] * (1 << i);
    }
    return total;
}
```

功能：计算并返回系统中所有空闲页面的总数

## 4. 测试验证

### 4.1 测试设计概述

`buddy_check()`函数实现了全面的测试验证，共包含7组测试用例，覆盖了伙伴系统的各种使用场景和边界条件。

### 4.2 测试用例详情

#### 测试1：基本分配和释放测试
- 验证单页分配与释放功能
- 确保分配的页面不重复
- 验证释放后内存可恢复

```c
struct Page *p1 = alloc_page();
struct Page *p2 = alloc_page();
assert(p1 != p2);
free_page(p1);
free_page(p2);
assert(nr_free_pages() == initial_free);
```

#### 测试2：2的幂次分配测试
- 验证4页、8页等2的幂次大小的块分配
- 验证大尺寸块的释放功能

```c
struct Page *p4 = alloc_pages(4);
struct Page *p8 = alloc_pages(8);
free_pages(p4, 4);
free_pages(p8, 8);
assert(nr_free_pages() == initial_free);
```

#### 测试3：非2的幂次分配测试
- 验证3页（实际分配4页）、5页（实际分配8页）等非2的幂次请求的处理
- 验证这类块的释放和内存恢复

```c
struct Page *p3 = alloc_pages(3);  // 应该分配4页
struct Page *p5 = alloc_pages(5);  // 应该分配8页
free_pages(p3, 3);
free_pages(p5, 5);
```

#### 测试4：块分裂测试
- 验证大块分配后分裂为小块的功能
- 验证分裂后的块释放后能否正确合并

```c
struct Page *big = alloc_pages(16);
struct Page *small1 = alloc_pages(1);
struct Page *small2 = alloc_pages(2);
free_pages(big, 16);
free_pages(small1, 1);
free_pages(small2, 2);
```

#### 测试5：边界条件测试
- 验证最大合法分配（1024页）
- 验证超过最大限制的分配请求被正确拒绝
- 验证异常情况（如0页分配）的处理

```c
size_t max_pages = 1 << (MAX_ORDER - 1);
struct Page *max_alloc = alloc_pages(max_pages);
struct Page *huge = alloc_pages(max_pages + 1);
assert(huge == NULL);
```

#### 测试6：压力测试
- 连续分配不同大小的块（1,2,4,8页）
- 验证所有块释放后内存完全恢复

```c
#define MAX_ALLOCS 20
struct Page *allocs[MAX_ALLOCS];
// 分配不同大小的块
// 释放所有分配的块
assert(nr_free_pages() == initial_free);
```

#### 测试7：伙伴合并测试
- 验证两个相邻的伙伴块释放后能否正确合并为更大的块
- 验证合并后的块可以被正确分配

```c
struct Page *buddy1 = alloc_pages(1);
struct Page *buddy2 = alloc_pages(1);
free_pages(buddy1, 1);
free_pages(buddy2, 1);
// 尝试分配2页块验证合并是否成功
struct Page *merged = alloc_pages(2);
```

## 5. 性能分析

- **分配时间复杂度**：O(logN)，其中N为最大块大小的阶数，最多需要分裂logN次
- **释放时间复杂度**：O(logN)，最多需要合并logN次
- **空间开销**：仅需要维护空闲链表和计数器，额外空间开销小

伙伴系统特别适合需要频繁分配和释放大小可变内存块的场景，通过2的幂次划分实现了高效的块管理和合并。
