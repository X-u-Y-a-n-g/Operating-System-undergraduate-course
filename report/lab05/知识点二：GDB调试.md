
# GDB调试

## Lab2: 了解Qemu是怎么运行一个访存指令

### 实验准备

我们在编译完成一个可以提供调试接口的Qemu之后，开始正式的实验，第一件事情就是创建三个终端，一个用于运行Ucore的调试模式，一个用于调试版本的Qemu调试，一个用来运行Ucore的GDB。

首先我们在项目的根目录第一个窗口创建debug。

```bash
make debug
```

接着我们在项目根目录第二个窗口开始gdb。

```bash
make gdb
```

最后我们将正在运行的qemu的debug接口接入在`riscv64-softmmu`目录下的gdb进行调试：

```bash
pgrep -f qemu-system-riscv64
gdb
(gdb) attach $pid
```

### 访存指令的关键调用路径以及如何在qemu的模拟中被翻译成为一个物理地址

我们发现一个访存指令：`sd`

![访存指令的跳转关键函数](image.png)

如何开启这个路径如上图：

![找到STORE方法](image-1.png)

接着我们可以选择`s`步入这个函数内部：

```txt
(gdb) s
440         RISCVCPU *cpu = RISCV_CPU(cs);
(gdb) s
object_dynamic_cast_assert (obj=0x6029fe240600, typename=0x6029d1253eb8 "riscv-cpu", file=0x6029d1253e88 "/opt/riscv/qemu-4.1.1/target/riscv/cpu_helper.c", line=440, func=0x6029d1254040 <__func__.3> "riscv_cpu_tlb_fill") at qom/object.c:772
772         trace_object_dynamic_cast_assert(obj ? obj->class->type->name : "(null)",
```

我们跟随`s`一直步入，我们在调试的过程中能够发现有如下这些函数点：

+ `trace_object_dynamic_cast_assert`
+ `_nocheck__trace_object_dynamic_cast_assert`
+ `qemu_loglevel_mask`

此时之后，我们能够看到riscv_cpu_tlb_fill函数执行到了：

```bash
(gdb) s
riscv_cpu_tlb_fill (cs=0x6029fe240600, address=2147573248, size=8, access_type=MMU_DATA_STORE, mmu_idx=3, probe=false, retaddr=129966525645704) at /opt/riscv/qemu-4.1.1/target/riscv/cpu_helper.c:451
451         ret = get_physical_address(env, &pa, &prot, address, access_type, mmu_idx);
(gdb) 
```

而这个正是在我们的关键调用路径上，并且从这里开始我们能够看到底层的这个获取物理地址的本质是什么：

![认知获取物理地址的方法一：通过找到的地方反向索引源代码](image-2.png)

相应的，我们还可以直接通过调试看看执行了哪些指令，我们在这个函数里面遇到普通语句就选择步入，遇到函数就选择跳过。

![步入函数调试发现如何获取物理地址](image-3.png)

这里的含义很明显，我们此时是M模式，并且我们这个访存指令是在虚拟内存初始化之前发生的。于是获取的地址就是我们需要找到的物理地址，所以直接返回翻译成功。

接着最后就是：

```c
    qemu_log_mask(CPU_LOG_MMU,
                  "%s address=%" VADDR_PRIx " ret %d physical " TARGET_FMT_plx
                  " prot %d\n", __func__, address, ret, pa, prot);

    if (riscv_feature(env, RISCV_FEATURE_PMP) &&
        (ret == TRANSLATE_SUCCESS) &&
        !pmp_hart_has_privs(env, pa, size, 1 << access_type, mode)) {
        ret = TRANSLATE_PMP_FAIL;
    }
    if (ret == TRANSLATE_PMP_FAIL) {
        pmp_violation = true;
    }
    if (ret == TRANSLATE_SUCCESS) {
        tlb_set_page(cs, address & TARGET_PAGE_MASK, pa & TARGET_PAGE_MASK,
                     prot, mmu_idx, TARGET_PAGE_SIZE);
        return true;
    } else if (probe) {
        return false;
    } else {
        raise_mmu_exception(env, address, access_type, pmp_violation);
        riscv_raise_exception(env, cs->exception_index, retaddr);
    }
```

这段代码是在一次内存访问发生 TLB miss 后：
1. 打日志
2. 先做地址翻译得到 pa/prot/ret
3. 若支持 PMP，则对 pa 再做 PMP 权限裁决（可能把成功变失败）
4. 成功：把该页映射写入 TLB，返回 true
5. 失败：
    a.`probe`：返回 false（不上升为异常）
    b. `非 probe`：按失败原因设置异常并抛出 trap

一个有趣的事情，再经历不知道多少次`c`后，我们终于跳转出来第一个执行：

![成功结束第一个方寸指令的访问](image-4.png)

### 单步调试页表翻译的部分

页表翻译的部分应该是需要到内存初始化`pmm_init()`的源代码那里。
是否会走页表翻译：通常需要 env->priv 为 S/U，且 CPU 有 MMU feature。

#### 一个十分棘手的问题：困在cpu_exec中

> 大模型解释说我是因为一直处于这个函数的步入状态，可以使用`finish`指令进行跳出。

然后我目标非常明确，就是对应的下面这代码

```C++
    CPUState *cs = env_cpu(env);
    int va_bits = PGSHIFT + levels * ptidxbits;
    target_ulong mask = (1L << (TARGET_LONG_BITS - (va_bits - 1))) - 1;
    target_ulong masked_msbs = (addr >> (va_bits - 1)) & mask;
    if (masked_msbs != 0 && masked_msbs != mask) {
        return TRANSLATE_FAIL;
    }

    int ptshift = (levels - 1) * ptidxbits;
    int i;

    for (i = 0; i < levels; i++, ptshift -= ptidxbits) {
        target_ulong idx = (addr >> (PGSHIFT + ptshift)) &
                           ((1 << ptidxbits) - 1);

        /* check that physical address of PTE is legal */
        target_ulong pte_addr = base + idx * ptesize;
        
        // ... 加载页表项（PTE）
        // ... 检查PTE的有效性和权限
        // ... 处理叶子页表项和非叶子页表项
    }

```

然后我们在pmm_init()函数中的check_alloc_page()结束之前完成这个工作就好：

于是我们打断点的位置是：

```bash
 b /workspace/nkucore/OS2025/lab2/kern/mm/pmm.c:122
```

```bash
 b /opt/riscv/qemu-4.1.1/target/riscv/cpu_helper.c:224
```

![随后就是喜闻乐见的单步调试环节](image-6.png)

![验证：过程和上面的源代码基本相似](image-7.png)

### qemu-4.1.1的源码中找到模拟cpu查找tlb的C代码

首先需要理解什么是查找tlb。

+ QEMU 在 tlb_index()/tlb_entry() 中把“MMU 模式 + 虚拟页号”映射到一个直接映射表项：先用页号与表大小掩码计算下标，再直接返回 CPUTLBEntry 指针，这就是软件层面的 “lookup TLB” 的第一步（include/exec/cpu_ldst.h (lines 162-181)）。
+ 查表后要判断是否命中：调用 tlb_hit() 检查页标签，不命中会先尝试在软件实现的 victim TLB 里查找，对应代码是 victim_tlb_hit()/VICTIM_TLB_HIT 宏（accel/tcg/cputlb.c (lines 975-1015)）。如果 victim 里有旧数据，就持锁交换主 TLB 和 victim TLB 的项，实现一次“二级”查找。
+ 对指令取址，get_page_addr_code() 展示了完整的查找流程：通过 cpu_mmu_index() 选 MMU，tlb_index()/tlb_entry() 拿到表项，命中直接返回 host 页指针，不命中则触发 victim/hard miss，再调用 tlb_fill() 去走目标 CPU 的 MMU（accel/tcg/cputlb.c (lines 1023-1053)）。
+ 数据访问同理：probe_write()、tlb_vaddr_to_host() 分别对写/任意访问进行查表并在 miss 时补充 TLB，同时判断 TLB_MMIO、TLB_RECHECK 等软件标志位来决定是否能直接返回 host 地址（accel/tcg/cputlb.c (lines 1061-1123)）。
+ 更复杂的原子访问通过 atomic_mmu_lookup() 完成：在查表之外还会验证对齐、权限以及 TLB_NOTDIRTY、TLB_MMIO 状态；若 miss，一样回落到 victim TLB 或 tlb_fill()（accel/tcg/cputlb.c (lines 1128-1194)）。
+ 真正的 TLB miss 由 tlb_fill() 统一处理，它调用目标 CPU 的 CPUClass::tlb_fill()（RISC-V、Xtensa 等各自实现的 MMU 查表逻辑），随后 tlb_set_page_with_attrs() 会把结果放入 env_tlb 表中（accel/tcg/cputlb.c (lines 868-880) 与 accel/tcg/cputlb.c (lines 697-837)）。


### qemu中模拟出来的tlb和我们真实cpu中的tlb有什么逻辑上的区别

+ QEMU 的 CPUTLBEntry 除了保存来宾物理页号/权限外，还保存 host 地址 addend、MMIO/NOTDIRTY/RECHECK 等软件标志，并配有 CPUIOTLBEntry 来指向 MemoryRegion（accel/tcg/cputlb.c (lines 788-834)）。真实硬件 TLB 只保存 PFN 与权限，由硬件 pipeline 使用，并不会存 host 地址或 I/O 区域的回调信息。
+ QEMU TLB 是完全由软件管理的直接映射数组，可按使用率自动扩缩容（tlb_dyn_init() 初始化、tlb_mmu_resize_locked() 根据窗口统计调整大小，accel/tcg/cputlb.c (lines 89-219)）。真实 CPU 的 TLB 容量/组相联度固定，由硬件替换策略控制。
+ QEMU 通过 tlb_set_page_with_attrs() 和 victim TLB (desc->vtable) 来处理替换、维护 dirty 统计并依赖自旋锁保护共享数据（accel/tcg/cputlb.c (lines 755-785)）。硬件 TLB 使用专用电路维持一致性，不会出现显式加锁或软件 victim 缓存。
+ QEMU 里 TLB miss 通过 CPUClass::tlb_fill() 回调执行目标架构定义的页表遍历，其执行需要进出仿真器并可能触发异常回调（accel/tcg/cputlb.c (lines 868-880)）。真实 CPU TLB miss 则直接由硬件状态机（或特定架构的硬件/软件配合，如 MIPS 的软件 TLB refill）在几个时钟周期内完成。
+ 最后，QEMU 的 TLB 数据结构在 tlb_flush_* 系列函数里由模拟 CPU 主动刷新，以保持与 guest 页表的一致；刷新还可能触发整表 resize、victim 表清理（accel/tcg/cputlb.c (lines 286-542)）。真实 CPU TLB flush 只需要执行指令（如 sfence.vma），由硬件自动使缓存失效，无需显式重建内存中的数组。

### 我询问大模型的问题（包含一个很有趣的问题！）

1. 请问怎么快速查看我安装在Ubuntu WSL上的qemu所在位置？

```bash
root@LAPTOP-9TNTQOLS:/workspace/nkucore# sudo find / -type d -name "qemu-4.1.1" 2>/dev/null
/opt/riscv/qemu-4.1.1
```

接着我们按照指导书上的意见进行编译就好了，很简单

同理，我能够：

```bash
root@LAPTOP-9TNTQOLS:/opt/riscv/qemu-4.1.1# find / -type d -name "*softmmu*" 2>/dev/null
/opt/riscv/qemu-4.1.1/riscv64-softmmu
/opt/riscv/qemu-4.1.1/riscv32-softmmu
```

2. 怎么确认我们系统里有两个Qemu呢?

+ **文件大小**：调试版（带调试信息）通常比正式版大2-3倍

于是我就使用了下面的指令，标准版是13M，但是能够看到调试信息版本是31M。

```C++
ls -lh ./qemu-system-riscv64
```

我们这里直接给出调试版本的路径和正式版本的路径，正式版本的路径可以使用`which qemu-system-riscv64`查找：

|版本|所在位置|
|---|---|
|正式版本|`/usr/local/bin/qemu-system-riscv64`|
|调试版本|`/opt/riscv/qemu-4.1.1/riscv64-softmmu/qemu-system-riscv64`|

3. 一个比较烦的问题，make gdb发现连接不上1234端口

> 这个问题问了不少次，只有最后一次解决了。

我们解决的方法是使用其他端口创建信息连接。

4. 比较常见的GDB调试指令有哪些？

```bash
# 查看寄存器的值
i r # 查看所有寄存器
i r pc #可以查看指定寄存器，比如pc寄存器

# 查看内存中的指令
# 格式字符：x(十六进制)、d(十进制)、s(字符串)、i(指令)
x/16i 0x1000 
x/10x $sp              # 十六进制查看10个字
x/20s 0x400000         # 查看20个字符串
x/8g 0x7fffffff        # 查看8个8字节

break/b <function>      # 函数断点
break/b <file>:<line>   # 行断点
break/b *<address>      # 地址断点
info breakpoints/i b    # 查看所有断点
delete/d <num>          # 删除断点
disable/enable <num>    # 禁用/启用断点
clear                   # 清除当前行断点

run/r                   # 运行程序
start                   # 开始执行并停在main函数
continue/c              # 继续运行
step/s                  # 单步进入（进入函数）
next/n                  # 单步跳过（不进入函数）
finish                  # 执行完当前函数
until <line>            # 运行到指定行
```

4. 怎么删除对应序号的断点?

```bash
(gdb) delete 4
```

## Lab5：gdb 调试系统调用以及返回

### ecall指令和sret指令是如何被qemu处理的

首先我们注意在`ecall`执行之前打上指令：

```bash
 # 这个指令是找到的那个位置
 break *0x800104
```

同时在另一个GDB中打上断点并且执行continue：

```bash
b trans_ecall
c
```

运行之后的截图：

![进入Debug的Ecall](image-8.png)

之后我们直接在Qemu的调试的GDB中进行步入调试观察：

![Qemu-Ecall:关键函数调用链](image-9.png)

当Qemu执行完成之后我们这里能够在Ucore的GDB这里能够看到：

```bash
(gdb) x/1i $pc
=> 0x800104 <syscall+44>:       ecall
(gdb) stepi
0xffffffffc0200e58 in __alltraps () at kern/trap/trapentry.S:123
123         SAVE_ALL
```

接着我们在Ucore这一端寻找`sret`指令，我们能够记得在RESTORE_ALL中有这个：

```asm
RESTORE_ALL
    # return from supervisor call
    sret
```

那么我们又知道这个RESTORE在`__trapret`函数中，于是我们执行：

```bash
b __trapret
```

接着我们在Qemu的GDB中添加`b trans_sret`进行测试，于是我们能够看到和ecall一样的入口流程：

> 注意清除掉`ecall`的相关断点，以防给自己造成麻烦

![进入trans_sret的翻译流程](image-10.png)

![进入trans_sret的翻译流程2](image-11.png)

之后我们就按照正常的方法去调试进入就好：

+ 翻译阶段：`trans_sret`,中间代码生成结束退出的时候会有`tcg_gen_exit_tb`
+ 运行sret的时候：首先执行sret的逻辑，`helper_sret`,接着设置我们的目标的运行模式`riscv_cpu_set_mode`,最后检查状态`riscv_has_ext / get_field`

### 指令翻译

我们能够发现，在执行ecall和sret这类汇编指令的时候的关键第一步就是这个TCG的中间代码翻译。

> 我们借助大模型对指令翻译进行简单的了解

原因：对于 QEMU 的 TCG（Tiny Code Generator）来说，这两类指令的处理方式与普通的算术指令（如 add）截然不同。**它们不能简单地翻译成宿主机（Host）的一条汇编指令，因为它们涉及到CPU 状态的全局改变和执行流的中断**。

| 特性 | 普通指令 (add, sub) | 关键指令 (ecall, sret) |
| :--- | :--- | :--- |
| TCG 翻译 | 映射为对应的 Host 汇编 (如 add -> add) | 映射为 `call helper_function` |
| 性能开销 | 极低，接近原生 | 高，涉及上下文切换和 C 函数调用 |
| TB 结构 | 通常在 TB 内部继续执行 | 强制结束当前 TB (End of Block) |
| 副作用 | 仅修改通用寄存器 | 修改 CSR、特权级、PC、可能刷新 TLB |
| 流控制 | 顺序执行 | 由 QEMU 主循环调度 |

### 思考一下另一个双重gdb调试的实验是否也涉及到了一些相关的内容

肯定涉及，也比较好验证，你可以使用下面这些函数进行打断点。

```C
/* 对应 ld (Load Doubleword) 指令 */
static bool trans_ld(DisasContext *ctx, arg_ld *a)
{
    // 调用通用的加载生成函数
    return gen_load(ctx, a, MemOp_MO_TEQ); // TEQ 表示 Target Endian Quadword (64-bit)
}

/* 对应 sd (Store Doubleword) 指令 */
static bool trans_sd(DisasContext *ctx, arg_sd *a)
{
    // 调用通用的存储生成函数
    return gen_store(ctx, a, MemOp_MO_TEQ);
}
```