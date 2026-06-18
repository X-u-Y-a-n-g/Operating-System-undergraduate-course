#include <mmu.h> # 定义物理页大小为4KB，PGSIZE=4096，4KB是2^12，而PGSHIFT=12就可以用来算地址位于哪个页，丢掉右边12位就是地址的页号了，通过align PGSHIFT可以实现页对齐，将变量放在页的初始位置
#include <memlayout.h> # 定义内核栈占两页，KSTACKPAGE=2，定义内核栈的大小KSTACKSIZE=8192（4096*2）

    .section .text,"ax",%progbits #.section是段标记，段名为.text，ax是这个段的权限，a表示运行时要占用内存，x表示可执行，%progbits表示有实际内容，已初始化
    .globl kern_entry # globl标记表明kern_entry是一个全局符号，kern_entry是一个标签，代表内核的入口地址
kern_entry:
    la sp, bootstacktop # la是一个伪指令，作用是加载地址，此处是将bootstacktop的地址加载给寄存器sp，这里bootstacktop是栈的顶部空间，sp是栈指针，指向栈的高地址侧，后续往低地址延伸，即往bootstack延伸，这里可能会有个疑问，在下方才会对bootstacktop初始化，那这里为什么会先用？原因是文件会先经过编译链接，在此时还未执行内核入口的代码，但下方的数据段已经把bootstacktop初始化好了

    tail kern_init # tail 是 RISC-V 的伪指令，等价于 jal x0, kern_init；jal 是跳转并链接（jump and link）；x0 是零寄存器，表示不保存返回地址（即不会返回），这里就是跳转到kern_init，kern_init是在init.c中，作用是输出"(THU.CST) os is loading ...\n"然后进入while(1)死循环

.section .data # 数据段
    # .align 2^12
    .align PGSHIFT # 页对齐
    .global bootstack # 使内核栈空间的起始地址在物理页的边界上
bootstack:
    .space KSTACKSIZE # .space是留出多大的空间，前面有一个bootstack，说明是从栈的底部开始留出内核栈空间大小-8KB的空间
    .global bootstacktop #标记留出空间后的位置，即栈的顶部地址为bootstacktop=bootstack+8192
bootstacktop: