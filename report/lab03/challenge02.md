
# Challenge 02

> 回答：在trapentry.S中汇编代码 `csrw sscratch, sp；csrrw s0, sscratch, x0`实现了什么操作，目的是什么？save all里面保存了stval scause这些csr，而在restore all里面却不还原它们？那这样store的意义何在呢？

## 了解汇编的命令符

首先我们要知道这两个汇编代码的指令分别是什么操作：

+ `csrw`: 意思是 “Control and Status Register Write”。它用于将一个通用寄存器的值写入到指定的控制状态寄存器中
+ `csrrw`: 意思是 “Control and Status Register Read/Write”。它**原子性地**同时完成读取和写入操作

怎么理解？这两者区别：

+ csrw: 只写操作。把一个通用寄存器的值写入CSR，不关心CSR原来的值。
+ csrrw: 读-改-写操作。原子性地将CSR的旧值读到一个通用寄存器，同时把一个新值写入CSR。

读取旧值到 s0，写入新值 x0 到 sscratch

一个易错点：

STORE x1, 1*REGBYTES(sp) 的意思是：将寄存器 x1 的值存储到内存地址 sp + 1*REGBYTES 处。
然后注意`x0`寄存器永远是0，知道这些之后就不难理解了。

## 回答一

实现的操作以及目的：

1. 保存原先的栈顶指针到sscratch（可以理解为临时寄存器），为什么做这一步操作，因为接下来会让栈顶指针向低地址空间延伸 36个寄存器的空间，然后第二个`csrrw`命令完成后，我们成功地将trap发生前的栈顶指针存在了`s0`变量处。
2. 然后会将`sscratch`清0。

> 为什么要清零呢？

```
/* Set sup0 scratch register to 0, indicating to exception vector
    that we are presently executing in the kernel */
write_csr(sscratch, 0);
```
为了表示我们现在在内核状态处理异常

## 更深入了解寄存器

sbadaddr 和 stval 是同一个寄存器，只是在 RISC-V 规范的不同版本中名称发生了变化.

scause：异常原因寄存器
sbadaddr (stval)：异常地址/值寄存器

性质：这些是**只读**的异常信息寄存器，**由硬件在异常发生时自动设置**

## 回答二

因为他们只是只读寄存器，但是如果遇到异常，硬件会自己设置他们。我git了OpenSBI的源代码，如下：

```C++
	if (next_virt) {
		/* Update VS-mode exception info */
		csr_write(CSR_VSTVAL, trap->tval);
		csr_write(CSR_VSEPC, regs->mepc);
		csr_write(CSR_VSCAUSE, trap->cause);
        ...
    	} else {
		/* Update S-mode exception info */
		csr_write(CSR_STVAL, trap->tval);
		csr_write(CSR_SEPC, regs->mepc);
		csr_write(CSR_SCAUSE, trap->cause);
        ...}
```

也不是OpenSBI完成的，所以就是硬件自己完成的。

Store的意义在于能够把这些信息存下来，因为我们不能够直接读取这些只读寄存器，然后后面对于`stvec`的两个模式都要用到这些寄存器的信息计算地址。