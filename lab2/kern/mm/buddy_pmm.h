#ifndef __KERN_MM_BUDDY_PMM_H__
#define __KERN_MM_BUDDY_PMM_H__

#include <pmm.h>

#define MAX_ORDER 11  // 支持最大 2^10 = 1024 页的分配，order范围是0到10

extern const struct pmm_manager buddy_pmm_manager;

// 伙伴系统的数据结构
struct buddy_zone {
    list_entry_t free_list[MAX_ORDER];      // 每个阶数的空闲链表 (0到MAX_ORDER-1)
    size_t nr_free[MAX_ORDER];              // 每个阶数的空闲块数量
    struct Page *base;                      // 内存区域的起始页面
    size_t total_pages;                     // 总页面数
};

#endif /* ! __KERN_MM_BUDDY_PMM_H__ */