
# Lab02

在计算机系统的最底层，我们知道每一个内存单元都有唯一的内存地址。但是当多个程序需要共享内存空间时，例如内核和用户程序都试图访问相同的物理地址，就会产生冲突。并且多个程序的不同连续内存空间的需求会导致内存碎片化的问题。

现在我们通过`sv39`页表机制去解决访问冲突问题。

+ 对于`sv39`，物理地址有56位，虚拟地址有39位

实际使用中，一个虚拟地址占用64位，只有低39位有效，我们规定63-39位的值必须等于第38位的值。实际就是：

```text
VA[38:0] 有效
VA[63:39] 必须与 VA[38] 相同
```

+ 无论物理地址还是虚拟地址，最后12位表示页内偏移，前面的部分表示物理页号或者虚拟页号

我们额外解释一下为什么这么设计。这是为了保证用户空间和内核地址空间自然分开。

| 地址类型  | 有效虚拟地址                    | 符号扩展结果 (放入 64位寄存器)       | 含义      |
| ----- | ------------------------- | ------------------------ | ------- |
| 用户态地址 | `0000000000_0000_0000h`   | 高位填 0 → `0000...0000`    | 位于低地址空间 |
| 内核态地址 | `1FFFFF_XXXXh` (VA[38]=1) | 高位填 1 → `FFFF_FFFF_XXXX` | 位于高地址空间 |

## 以页为单位管理物理内存

你需要建立起一个对虚拟内存空间的认知，页是虚拟内存空间的基本单位，那么有多少页就一位置虚拟内存空间有多大，我们存储索引页的方式就是用页表。

对于所有页表，页表项的格式是一致的。页表项的任务就是**描述一个虚拟页号如何映射到一个物理页号**。具体格式我们不多在文档里展开，自行查阅。值得强调的是：

+ 53-10共44位为一个物理页号
+ D为脏页位，A为使用位，G为全局位，U为1时，许可用户态程序映射
+ 3 - `X`,2 - `W`,1 - `R`,分别表示是否可执行、是否可写、是否可读的状态，后面这三个signal互相配合完成一系列功能。

## 多级页表

使用多级页表的原因：
+ 只用一级页表时，虚拟地址39位-页内偏移12位=27位虚拟页号，则有$2^{27}$项8字节，要使用1GB来存储页表，在程序未运行时，有很多页表项是空的，没必要存储，所以用树状结构可以实现按需增补，三级页表只用一个表示“大大页”的大页表项为空值就可以表示原先一级页表的$2^{18}$个页表项为空值

页表的基址存在于一个特殊的寄存器`satp`:

|63-60|59-44|43-0|
|---|---|---|
|MODE|ASID|PPN|

+ MODE表示当前页表的模式，我们只需要知道`0000`表示不使用页表，直接使用物理地址。`1000`表示`sv39`页表，虚拟内存空间大小为512GiB。
+ PPN就是页表基址所在的物理地址

![多杰页表示意图](image.png)

我们这次的三级页表架构，本质上就是将27位的虚拟地址划分为 `9+9+9`，前9位表示最大页的可以控制$2^9$个“大大页”，9位其实表示在最大页上的偏移量，中间9位表示“大大页”可以控制$2^9$个“大页”，9位也是在“大大页”上的偏移量，以此类推。

另外三级和二级页表项不一定要指向下一级页表，三级页表直接指向物理地址，一项代表1GB页，二级页表指向物理地址，一项代表2MB页。

## 分页机制实现

1. 首先将内核的第一行代码放入高地址空间（虚拟地址空间），这样后续内核代码都会基于这个地址进行排布（kernel.ld中）

> 为什么此时需要页表，原因在于CPU此时处于Bare模式，会将地址都当成物理地址处理。

2. 构造“翻译字典”——页表，我们首先声明构造出来一定内存的三级页表

```asm
.section .data
    .global boot_page_table_sv39
# 分配 4KiB 内存给预设的三级页表
boot_page_table_sv39:
    # 0xffffffff_c0000000 map to 0x80000000 (1G)
    # 前 511 个页表项均设置为 0 ，因此 V=0 ，意味着是空的(unmapped)
    .zero 8 * 511
    # 设置最后一个页表项，PPN=0x80000，标志位 VRWXAD 均为 1
    .quad (0x80000 << 10) | 0xcf # VRWXAD
```

3. 让`satp`寄存器指向这个页表,并且更新`satp`寄存器，然后刷新TLB

```asm
    # t0 := 三级页表的虚拟地址
    lui     t0, %hi(boot_page_table_sv39)
    # t1 := 0xffffffff40000000 即虚实映射偏移量
    li      t1, 0xffffffffc0000000 - 0x80000000
    # t0 减去虚实映射偏移量 0xffffffff40000000，变为三级页表的物理地址
    sub     t0, t0, t1
    # t0 >>= 12，变为三级页表的物理页号
    srli    t0, t0, 12

    # t1 := 8 << 60，设置 satp 的 MODE 字段为 Sv39
    li      t1, 8 << 60
    # 将刚才计算出的预设三级页表物理页号附加到 satp 中
    or      t0, t0, t1
    # 将算出的 t0(即新的MODE|页表基址物理页号) 覆盖到 satp 中
    csrw    satp, t0
    # 使用 sfence.vma 指令刷新 TLB
    sfence.vma
```
### 问题与解答
对于哪些物理内存空间需要建立页映射关系？
+ 内核空间与用户代码空间

具体的页映射关系是什么？
+ 如果是三级页表，就是一共39位，9位三级页表页号（1GB大大页），9位二级页表页号（2MB大页），9位一级页表页号（4KB页），12位页内偏移（结合44位PPN左移12位接上12位页内偏移一共56位，最高的8位始终是0，不会用到，这样就拿到了物理地址）

页目录表的起始地址设置在哪里？
+ 在satp中

页表的起始地址设置在哪里，需要多大空间？
+ 设置在PPN，当前级 PTE 的 PPN 字段（26+9+9=44 位）给出 下一级页表所在的 4 KiB 物理页号

如何设置页目录表项的内容？
+ |63-60|59-44|43-0|
  |---|---|---|
  |MODE|ASID|PPN|

如何设置页表项的内容？
+ |63-54|	53-28|	27-19|	18-10|	9-8|	7|	6|	5|	4|	3|	2|	1|	0|
  |---|---|---|---|---|---|---|---|---|---|---|---|---|
  |Reserved|	PPN[2]|	PPN[1]|	PPN[0]|	RSW|	D|	A|	G|	U|	X|	W|	R|	V|
  |10|	26|	9|	9|	2|	1|	1|	1|	1|	1|	1|	1|	1|


## 物理内存管理实现

在管理虚拟内存之前，我们首先需要能够管理物理内存。

物理内存管理应当为虚拟内存管理提供这样的接口：

+ 检查当前还有多少空闲的物理页，返回空闲的物理页数目
+ 给出n，尝试分配n个物理页，可以返回一个起始地址和连续的物理页数目，也可能分配一些零散的物理页，返回一个连起来的链表。
+ 给出起始地址和n，释放n个连续的物理页

参考`libs/list.h`和`libs/defs.h`文件

定义了可以连成链表的Page结构体和一系列对它做操作的宏。这个结构体用来管理物理内存。此时，page_link 就是 list_entry 类型（通用双向链表）的节点，它把一批 Page 串起来形成空闲链表。但是当我们在链表中遍历时，手里只有 list_entry*，要怎么拿到它对应的 Page* 呢？

这里就用到了 `le2page` 宏。它的作用是，给定 list_entry* le，以及 member = page_link，利用 to_struct 宏，从 le 的地址向前偏移Page结构体中page_link的偏移，得到 Page 结构体的首地址，最终返回 Page*。

## Page数据结构

```txt
struct Page 实例：
+-------------------+   <-- base 指针指向这里
| int ref           |
| uint64_t flags    |
| unsigned int property |<--块大小
| list_entry_t page_link |  <-- 这是链表节点
|   prev pointer    |
|   next pointer    |
| list_entry_t pra_page_link |
| uintptr_t pra_vaddr |
+-------------------+
```

```txt
#define SetPageReserved(page)       set_bit(PG_reserved, &((page)->flags))<--置为内核页
#define ClearPageReserved(page)     clear_bit(PG_reserved, &((page)->flags))
#define PageReserved(page)          test_bit(PG_reserved, &((page)->flags))<--返回标志
#define SetPageProperty(page)       set_bit(PG_property, &((page)->flags))<--置空闲头页
#define ClearPageProperty(page)     clear_bit(PG_property, &((page)->flags))
#define PageProperty(page)          test_bit(PG_property, &((page)->flags))
```

其中有两个标志位，PG_reserved为0表示整页永远保留给内核，alloc_pages() 必须跳过它；释放阶段也不会把它挂回空闲链表，为1就是普通页，PG_property为1则是连续空闲块的第一页。
## 物理内存探测

> Qemu 规定的 DRAM 物理内存的起始物理地址为 0x80000000 。而在 Qemu 中，可以使用 -m 指定 RAM 的大小，默认是 128MiB 。因此，默认的 DRAM 物理内存地址范围就是 `[0x80000000,0x88000000)`，其中`[0x80000000,0x80200000)` 被 OpenSBI 占用
> 我们可以用来存别的东西的物理内存的物理地址范围是：`[KernelEnd, 0x88000000)` 。这里的 KernelEnd 为内核代码结尾的物理地址。在 kernel.ld 中定义的`end` 符号为内核代码结尾的虚拟地址。

操作系统怎样知道物理内存所在的那段物理地址呢？在 RISC-V 中，这个一般是由 bootloader ，即 OpenSBI 来完成的，**OpenSBI 会将其地址保存在 `a1` 寄存器中**

然后我们读取存储CPU核心号、设备树内存地址写入到`boot_hartid`和`boot_dtb`中。

```asm
   # a0: hartid
    # a1: dtb physical address
    # save hartid and dtb address
    la t0, boot_hartid
    sd a0, 0(t0)
    la t0, boot_dtb
    sd a1, 0(t0)
```

接着，通过`dbt_init()`函数将内存的起点和大小读取到了全局变量`memory_base`和`memory_size`中，我们会在物理内存管理初始化的时候用到这些信息。

首先会调用一个init_pmm_manager()，pmm_manager是用来做页面分配的，而对于不同的页面分配策略，可以通过修改init_pmm_manager()中的pmm_manager实现不同的初始化。

我们用`page_init()`函数给这些管理物理内存的`PAGE`结构体做初始化

在page_init()中，有如下代码需要进一步解释
```C
uint64_t maxpa = mem_end;
    if (maxpa > KERNTOP) {
        maxpa = KERNTOP;
    }
    //这个代码中maxpa是物理内存顶，KERNTOP是内核空间物理内存顶，这个条件语句用来防止内核空间溢出
extern char end[];
    pages = (struct Page *)ROUNDUP((void *)end, PGSIZE);
    //pages 指针指向“内核末尾”之后的一页，用来放 struct Page 数组。
for (size_t i = 0; i < npage - nbase; i++) {
        SetPageReserved(pages + i);
    }
    //内核后的页全都设为保留
uintptr_t freemem = PADDR((uintptr_t)pages +
                sizeof(struct Page) * (npage - nbase));
    //计算“Page 结构数组本身”结束之后的第一个物理地址，后面会进行页对齐，这个页后面就是可被用户使用的页，把这一块空间通过init_memmap()给页分配器
```
## 页面分配算法

较为关键的，是一开始如何初始化所有可用页面，以及如何分配和释放页面。

所谓`First Fit`算法就是当需要分配页面时，它会**从空闲页块链表中找到第一个适合大小的空闲页块，然后进行分配**。当释放页面时，它会将释放的页面添加回链表，并**在必要时合并相邻的空闲页块**，以最大限度地减少内存碎片。

---

## 实验流程与要求概述

+ `kern_entry`函数修改

主要任务是设置虚拟内存管理，将三级页表的物理地址和`Sv39`模式位写入`satp`寄存器，建立内核的虚拟空间（为后续分页机制建立做准备）

+ `kern_init`函数修改

调用`pmm_init`函数完成物理内存管理；调用`idt_init`函数，执行终端和异常相关的初始化工作

```C
// kern/mm/pmm.c
/* pmm_init - initialize the physical memory management */
void pmm_init(void) {
    // We need to alloc/free the physical memory (granularity is 4KB or other size).
    // So a framework of physical memory manager (struct pmm_manager)is defined in pmm.h
    // First we should init a physical memory manager(pmm) based on the framework.
    // Then pmm can alloc/free the physical memory.
    init_pmm_manager();

    // detect physical memory space, reserve already used memory,
    // then use pmm->init_memmap to create free page list
    page_init();

    // use pmm->check to verify the correctness of the alloc/free function in a pmm
    check_alloc_page();

    extern char boot_page_table_sv39[]; //我们把汇编里定义的页表所在位置的符号声明进来
    satp_virtual = (pte_t*)boot_page_table_sv39;
    satp_physical = PADDR(satp_virtual);//然后输出页表所在的地址
    cprintf("satp virtual address: 0x%016lx\nsatp physical address: 0x%016lx\n", satp_virtual, satp_physical);
}
```

补充说明：

1. `libs/list.h`：定义了通用双向链表结构以及相关的查找、插入等基本操作，这是建立基于链表方法的物理内存管理（以及其他内核功能）的基础。其他有类似双向链表需求的内核功能模块可直接使用 list.h 中定义的函数。

整体流程：

1. 探测可用的物理内存资源与所在位置
2. 规定页面大小划分整个物理内存空间，以此为最小分配单位管理物理内存
3. 管理在内核中运行的每页内存，设定可用状态（`free`,`used`,`reserved`）
4. ucore建立页表，启动分页机制。让CPU的MMU把预先建立好的页表中的页表项读入到TLB中
5. 根据页表项描述的虚拟页与物理页帧对应关系完成CPU对内存的读写和执行操作。

需要能够清楚回答两个问题：

1. 如何建立虚拟地址和物理地址之间的联系
2. 如何在现有ucore的基础上实现物理内存页分配算法
