# Challenge 01

## 描述与理解中断流程

> 描述ucore中处理中断异常的流程（从异常的产生开始），其中mov a0，sp的目的是什么？SAVE_ALL中寄寄存器保存在栈中的位置是什么确定的？对于任何中断，__alltraps 中都需要保存所有寄存器吗？请说明理由。

### 中断流程（从U模式开始）

1. U模式执行ecall指令或发生页错误或有ebreak触发断点，以及定时器也会在指定时间触发时钟中断
   + sepc自动保存了被中断指令的虚拟地址（pc），便于后续恢复执行
   + scause记录一个编码指出中断或异常的具体原因
   + stval记录具体内容，对缺页就记录访存地址，对非法指令就记录指令内容
   + sstatus：SIE -> SPIE ；SIE = 0；SPP保存进入S态之前的模式
2. 跳转stvec寄存器中的中断处理程序入口（**trapentry.S中的__alltraps**）：用`SAVE_ALL`保存上下文并利用a0将上下文结构体传递给trap.c中的`trap`函数，利用jal跳转trap函数并用ra存储`__trapret`的地址便于返回
   + stvec把不同种类的中断映射到对应的中断处理程序。最低两个二进制位代表模式：
     + 00：高62位存储的是唯一的中断处理程序的地址（偏移2位）
     + 01：高62位存储的是中断向量表基址
   + `SAVE_ALL`汇编宏用于先将原先栈顶指针通过csrw保存到sscratch中再通过把trapframe结构体放到栈顶再存储32个通用寄存器的值与4个与中断相关的CSR（sstatus、sepc、sbadvaddr、scause）
3. trap.c中的`trap`调用`trap_dispatch`，`trap_dispatch`通过scause的最高位判断是中断还是异常，如果是中断调用`interrupt_handler`，如果是异常调用`exception_handler`
> 代码中实际比较的并不直接是scause的最高位，而是相当于是将这个寄存器看成一个有符号数，如果小于0就说明最高位是1
> ```c++
> if ((intptr_t)tf->cause < 0) {
>        // interrupts
>        interrupt_handler(tf);
> }
> ```
4. 对于`interrupt_handler`，会先处理scause使最高位置0，接着两个函数都用一个switch语句，来获得对不同的scause的处理，每一个case都是在riscv.h文件中宏定义的一个常量，遵循riscv ISA 标准，如果处理时要涉及硬件比如设置定时器就要主动执行`ecall`指令陷入M模式，处理好后再用`mret`返回
5. 返回到`__trapret`后执行`RESTORE_ALL`汇编宏恢复寄存器值，执行`sret`同时恢复sepc和sstatus.SIE的状态，**在trap函数的执行过程中可能会修改sepc的值，所以函数的参数类型是指针**，对于系统调用，这通常是 ecall指令的下一条指令地址（即sepc + 4）；对于中断，这是被中断打断的指令地址（即sepc）；对于进程切换，这是新进程的起始地址。而后将sepc赋给pc，并将SIE恢复为SPIE的值。然后，将sstatus.SPP设置为 0，表示要返回到 U 模式。
> **疑问**
> 框架中的trapentry.S中缺失将SPP置0这一步，是因为还是S模式所以不置0实现同级返回吗