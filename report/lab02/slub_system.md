
# 简洁实现SLUB

我们的上层是SLUB，下层是First-Fit实现的简化版的Buddy System

```text
slub_init()
   │
   ├─► free_area_init()    → 初始化全局空闲链表
   └─► slab_pool_init()    → 初始化 slab 元信息池

slub_init_memmap(base, n)
   └─► 把物理页注册为可分配块

alloc_pages(n)
   ├─► (n ≤ 32?) 是 → slab_try_alloc_from_existing()
   │                   ├─ 有空(在位图中调用 bitmap_find_run_zeros() 查找 n 个连续 0；) → 位图置位 → 返回页
   │                   └─ 无空 → slab_alloc_from_new() → 新建 slab
   └─► (n > 32) → free_area_alloc() //相当于Buddy System

free_pages(base, n)
   ├─► 属于 slab → 位图清位 → 若全空 slab_try_release_if_empty() 
   └─► 否 → free_area_free() //说明是直接从 free_area 拿的大块页
```

下层就是原生态的First-Fit：free_area 是一个“地址有序的整页空闲块链表 + property 标记 + 左右合并”的简化伙伴层