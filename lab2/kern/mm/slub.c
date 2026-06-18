#include <pmm.h>
#include <list.h>
#include <string.h>
#include <defs.h>      // for offsetof
#include <slub.h>

/*
 * 页级 SLUB（每个 slab 管理 SLAB_NPAGES 个“页对象”，位图分配连续 n 页）。
 * 小请求(<=SLAB_NPAGES)优先从现有 slab；找不到则新建 slab；再不行回退底座 free_area。
 * 大请求(>SLAB_NPAGES)直接走 free_area（First-Fit）。
 */

#ifndef SLAB_NPAGES 
#define SLAB_NPAGES 32u
#endif

#ifndef MAX_SLABS
#define MAX_SLABS 128
#endif

/* --------- slab 定义 --------- */
struct slab {
    struct Page *base;
    uint32_t    npages;
    uint32_t    free_count;
    uint64_t    bitmap[(SLAB_NPAGES + 63) / 64];
    list_entry_t link;
    int         in_use;
};
typedef struct slab slab_t;

#ifndef to_struct
#define to_struct(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))
#endif
#define le2slab(le) to_struct((le), struct slab, link)

/* --------- 使用全局 free_area_t 定义 --------- */
static free_area_t free_area;
#define free_list (free_area.free_list)
#define nr_free   (free_area.nr_free)


/* SLUB 层：所有 slab 的链表与对象池 */
static list_entry_t slab_list;
static slab_t       slab_pool[MAX_SLABS];

/* =========================================
 *            位图辅助
 * ========================================= */
static inline int bitmap_test(uint64_t *bm, uint32_t idx) {
    return (bm[idx >> 6] >> (idx & 63)) & 1ULL;
}
static inline void bitmap_set_range(uint64_t *bm, uint32_t start, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) bm[(start+i)>>6] |= (1ULL << ((start+i)&63));
}
static inline void bitmap_clear_range(uint64_t *bm, uint32_t start, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) bm[(start+i)>>6] &= ~(1ULL << ((start+i)&63));
}
static int bitmap_find_run_zeros(uint64_t *bm, uint32_t cap, uint32_t n) {
    if (n == 0 || n > cap) return -1;
    uint32_t run = 0, begin = 0;
    for (uint32_t i = 0; i < cap; i++) {
        if (!bitmap_test(bm, i)) { if (run++ == 0) begin = i; if (run == n) return (int)begin; }
        else run = 0;
    }
    return -1;
}

/* =========================================
 *       free_area：First-Fit 实现
 * ========================================= */
static void free_area_init(void) { list_init(&free_list); nr_free = 0; }

static void free_area_free(struct Page *base, size_t n) {
    assert(n > 0);
    for (struct Page *p = base; p != base + n; p++) {
        assert(!PageReserved(p) && !PageProperty(p));
        p->flags = 0; set_page_ref(p, 0);
    }
    base->property = n; SetPageProperty(base); nr_free += n;

    if (list_empty(&free_list)) { list_add(&free_list, &(base->page_link)); }
    else {
        list_entry_t *le = &free_list;
        while ((le = list_next(le)) != &free_list) {
            struct Page *q = le2page(le, page_link);
            if (base < q) { list_add_before(le, &(base->page_link)); break; }
            if (list_next(le) == &free_list) { list_add(le, &(base->page_link)); break; }
        }
    }
    // 左合并
    list_entry_t *le = list_prev(&(base->page_link));
    if (le != &free_list) {
        struct Page *L = le2page(le, page_link);
        if (L + L->property == base) {
            L->property += base->property; ClearPageProperty(base);
            list_del(&(base->page_link)); base = L;
        }
    }
    // 右合并
    le = list_next(&(base->page_link));
    if (le != &free_list) {
        struct Page *R = le2page(le, page_link);
        if (base + base->property == R) {
            base->property += R->property; ClearPageProperty(R);
            list_del(&(R->page_link));
        }
    }
}

static struct Page *free_area_alloc(size_t n) {
    assert(n > 0);
    if (n > nr_free) return NULL;
    list_entry_t *le = &free_list;
    while ((le = list_next(le)) != &free_list) {
        struct Page *p = le2page(le, page_link);
        if (p->property >= n) {
            list_entry_t *prev = list_prev(&(p->page_link));
            list_del(&(p->page_link));
            if (p->property > n) {
                struct Page *remain = p + n;
                remain->property = p->property - n; SetPageProperty(remain);
                list_add(prev, &(remain->page_link));
            }
            nr_free -= n; ClearPageProperty(p);
            return p;
        }
    }
    return NULL;
}

/* =========================================
 *           SLUB：slab 管理
 * ========================================= */
static void slab_pool_init(void) {
    list_init(&slab_list);
    for (int i = 0; i < MAX_SLABS; i++) slab_pool[i].in_use = 0;
}

static slab_t *slab_new(struct Page *base, uint32_t npages) {
    for (int i = 0; i < MAX_SLABS; i++) {
        slab_t *s = &slab_pool[i];
        if (!s->in_use) {
            s->in_use = 1; s->base = base; s->npages = npages;
            s->free_count = npages; memset(s->bitmap, 0, sizeof(s->bitmap));
            list_add(&slab_list, &s->link);
            return s;
        }
    }
    return NULL;
}

static struct Page *slab_try_alloc_from_existing(uint32_t n) {
    list_entry_t *le = &slab_list;
    while ((le = list_next(le)) != &slab_list) {
        slab_t *s = le2slab(le);
        if (s->free_count < n) continue;
        int start = bitmap_find_run_zeros(s->bitmap, s->npages, n);
        if (start >= 0) {
            bitmap_set_range(s->bitmap, (uint32_t)start, n);
            s->free_count -= n;
            struct Page *ret = s->base + start;
            for (uint32_t i = 0; i < n; i++) { ClearPageProperty(ret+i); set_page_ref(ret+i, 0); }
            return ret;
        }
    }
    return NULL;
}

static struct Page *slab_alloc_from_new(uint32_t n) {
    struct Page *base = free_area_alloc(SLAB_NPAGES);
    if (!base) return NULL;
    slab_t *s = slab_new(base, SLAB_NPAGES);
    if (!s) { free_area_free(base, SLAB_NPAGES); return NULL; }
    bitmap_set_range(s->bitmap, 0, n); s->free_count -= n;
    struct Page *ret = s->base;
    for (uint32_t i = 0; i < n; i++) { ClearPageProperty(ret+i); set_page_ref(ret+i, 0); }
    return ret;
}

static int range_belongs_to_slab(struct Page *base, uint32_t n, slab_t **pslab, uint32_t *pidx) {
    list_entry_t *le = &slab_list;
    while ((le = list_next(le)) != &slab_list) {
        slab_t *s = le2slab(le);
        if (base >= s->base && (base + n) <= (s->base + s->npages)) {
            *pslab = s; *pidx = (uint32_t)(base - s->base); return 1;
        }
    }
    *pslab = NULL; *pidx = 0; return 0;
}

static void slab_try_release_if_empty(slab_t *s) {
    if (s->free_count == s->npages) {
        free_area_free(s->base, s->npages);
        list_del(&s->link);
        s->in_use = 0; s->base = NULL; s->npages = 0; s->free_count = 0;
        memset(s->bitmap, 0, sizeof(s->bitmap));
    }
}

/* pmm_manager 接口实现 */
static void slub_init(void) {
    free_area_init();
    slab_pool_init();
}

static void slub_init_memmap(struct Page *base, size_t n) {
    assert(n > 0);
    for (struct Page *p = base; p != base + n; p++) {
        assert(PageReserved(p)); p->flags = p->property = 0; set_page_ref(p, 0);
    }
    base->property = n; SetPageProperty(base); nr_free += n;

    if (list_empty(&free_list)) { list_add(&free_list, &(base->page_link)); return; }
    list_entry_t *le = &free_list;
    while ((le = list_next(le)) != &free_list) {
        struct Page *q = le2page(le, page_link);
        if (base < q) { list_add_before(le, &(base->page_link)); return; }
        if (list_next(le) == &free_list) { list_add(le, &(base->page_link)); return; }
    }
}

static struct Page *slub_alloc(size_t n) {
    assert(n > 0);
    if (n <= SLAB_NPAGES) {
        struct Page *p = slab_try_alloc_from_existing((uint32_t)n);
        if (p) return p;
        p = slab_alloc_from_new((uint32_t)n);
        if (p) return p;
        return free_area_alloc(n); // 极端碎片化回退
    }
    return free_area_alloc(n);     // 大块请求
}

static void slub_free(struct Page *base, size_t n) {
    assert(n > 0);
    slab_t *s; uint32_t idx = 0;
    if (range_belongs_to_slab(base, (uint32_t)n, &s, &idx)) {
        for (uint32_t i = 0; i < n; i++) assert(bitmap_test(s->bitmap, idx+i) == 1);
        bitmap_clear_range(s->bitmap, idx, (uint32_t)n); s->free_count += (uint32_t)n;
        for (uint32_t i = 0; i < n; i++) { (base+i)->flags = 0; set_page_ref(base+i, 0); ClearPageProperty(base+i); }
        slab_try_release_if_empty(s);
        return;
    }
    free_area_free(base, n);
}

static size_t slub_nr_free_pages(void) {
    size_t total = nr_free;
    list_entry_t *le = &slab_list;
    while ((le = list_next(le)) != &slab_list) {
        slab_t *s = le2slab(le);
        total += s->free_count;
    }
    return total;
}

/* ---- 自检：保持与 default_pmm 的 check 语义一致（略） ---- */
static void basic_check(void) {
    struct Page *p0 = alloc_page(), *p1 = alloc_page(), *p2 = alloc_page();
    assert(p0 && p1 && p2);
    assert(p0 != p1 && p0 != p2 && p1 != p2);
    assert(page2pa(p0) < npage * PGSIZE && page2pa(p1) < npage * PGSIZE && page2pa(p2) < npage * PGSIZE);

    list_entry_t free_list_store = free_list; list_init(&free_list);
    unsigned int nr_free_store = nr_free; nr_free = 0;
    list_entry_t slab_list_store = slab_list; list_init(&slab_list);
    for (int i = 0; i < MAX_SLABS; i++) slab_pool[i].in_use = 0;

    assert(alloc_page() == NULL);

    free_page(p0); free_page(p1); free_page(p2);
    assert(slub_nr_free_pages() == 3);

    p0 = alloc_page(); p1 = alloc_page(); p2 = alloc_page();
    assert(p0 && p1 && p2 && alloc_page() == NULL);

    free_page(p0);
    assert(alloc_page() == p0);
    assert(alloc_page() == NULL);

    // 还原
    free_page(p1); free_page(p2);
    free_list = free_list_store; nr_free = nr_free_store; slab_list = slab_list_store;
}

static void slub_check(void) {
    int count = 0, total = 0;
    list_entry_t *le = &free_list;
    while ((le = list_next(le)) != &free_list) {
        struct Page *p = le2page(le, page_link);
        assert(PageProperty(p)); count++; total += p->property;
    }
    size_t grand = total;
    le = &slab_list;
    while ((le = list_next(le)) != &slab_list) {
        slab_t *s = le2slab(le); grand += s->free_count;
    }
    assert(grand == slub_nr_free_pages());

    basic_check();

    struct Page *p0 = alloc_pages(5);    assert(p0);
    struct Page *p1 = alloc_pages(8);    assert(p1);
    struct Page *p2 = alloc_pages(12);   assert(p2);
    free_pages(p1, 8);
    struct Page *q1 = alloc_pages(8);    assert(q1); free_pages(q1, 8);
    free_pages(p0, 5); free_pages(p2, 12);

    struct Page *big = alloc_pages(SLAB_NPAGES + 4); assert(big);
    free_pages(big, SLAB_NPAGES + 4);
}

const struct pmm_manager slub_pmm_manager = {
    .name = "slub_pmm_manager",
    .init = slub_init,
    .init_memmap = slub_init_memmap,
    .alloc_pages = slub_alloc,
    .free_pages = slub_free,
    .nr_free_pages = slub_nr_free_pages,
    .check = slub_check,
};
