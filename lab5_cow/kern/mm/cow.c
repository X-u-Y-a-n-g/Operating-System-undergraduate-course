#include <vmm.h>
#include <pmm.h>
#include <mmu.h>
#include <error.h>
#include <riscv.h>
#include <string.h>

volatile unsigned int pgfault_num = 0;

static int
do_cow_fault(struct mm_struct *mm, uintptr_t la, pte_t *ptep)
{
    struct Page *page = pte2page(*ptep);
    if (page_ref(page) > 1)
    {
        struct Page *newpage = alloc_page();
        if (newpage == NULL)
        {
            return -E_NO_MEM;
        }
        memcpy(page2kva(newpage), page2kva(page), PGSIZE);
        uint32_t perm = (*ptep & PTE_USER) | PTE_W;
        int ret = page_insert(mm->pgdir, newpage, la, perm);
        if (ret != 0)
        {
            free_page(newpage);
            return ret;
        }
    }
    else
    {
        *ptep = (*ptep | PTE_W) & ~PTE_COW;
        tlb_invalidate(mm->pgdir, la);
    }
    return 0;
}

int do_pgfault(struct mm_struct *mm, uint32_t cause, uintptr_t addr)
{
    pgfault_num++;

    if (mm == NULL)
    {
        return -E_INVAL;
    }

    uintptr_t la = ROUNDDOWN(addr, PGSIZE);
    struct vma_struct *vma = find_vma(mm, la);
    if (vma == NULL || la < vma->vm_start)
    {
        return -E_INVAL;
    }

    pte_t *ptep = get_pte(mm->pgdir, la, 0);
    if (ptep == NULL || !(*ptep & PTE_V))
    {
        return -E_INVAL;
    }

    bool write_fault = (cause == CAUSE_STORE_PAGE_FAULT);
    if ((*ptep & PTE_COW) && write_fault)
    {
        lock_mm(mm);
        int ret = do_cow_fault(mm, la, ptep);
        unlock_mm(mm);
        return ret;
    }

    return -E_INVAL;
}
