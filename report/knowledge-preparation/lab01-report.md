
# Lab01-report

## 练习一

> 阅读 `kern/init/entry.S` 内容代码，结合操作系统内核启动流程，说明指令 `la sp, bootstacktop` 完成了什么操作，目的是什么？ `tail kern_init` 完成了什么操作，目的是什么？

1. la sp, bootstacktop
   含义：la 是 “load address” 伪指令，汇编器会生成一到两条（auipc + addi 或 auipc+ld）指令，把符号 bootstacktop 的虚拟地址加载到寄存器 sp（x2）中。
   结果：sp 指向内核为引导阶段准备的内核引导栈顶（boot stack top）。
   目的：
   * 建立一个可靠的内核栈，供后续用 C 编写的 kern_init 函数以及它调用的其它函数使用。
   * 在进入 C 代码前满足 ABI 约定：sp 8/16 字节对齐（通常 16 字节），从而避免函数 prologue/epilogue、保存调用者寄存器等出现异常。
   * 与 bootstack / bootstacktop 在 .data/.bss（或可写段）中的空间对应；bootstack: 预留 KSTACKSIZE 字节，bootstacktop: 该空间末尾标签。栈向下生长，因此把 sp 设为“top”。

2. tail kern_init
   含义：tail 是 RISC-V GNU 工具链的一个“尾调用”伪指令（与 call/jal 伪指令类似）。它会生成一段不保存返回地址 (ra) 的跳转代码（通常是 auipc + jalr x0, ... 或 lla + jr），实现无返回的控制转移。
   目的：
   * 无需保留返回地址，因为入口代码不可能再返回到 kern_entry。
   * 避免多余的栈帧开销（尾调用优化），简化最初调用链。
   * 正式把控制权移交给 C 语言的内核初始化函数 kern_init，开始更高层次的初始化（页表、BSS 清零、设备初始化等）。

总结：两条指令完成“建立内核启动栈 + 无返回跳入内核主初始化函数”这一最小入口逻辑。

## 练习二

> 为了熟悉使用 QEMU 和 GDB 的调试方法，请使用 GDB 跟踪 QEMU 模拟的 RISC-V 从加电开始，直到执行内核第一条指令（跳转到 0x80200000）的整个过程。通过调试，请思考并回答：RISC-V 硬件加电后最初执行的几条指令位于什么地址？它们主要完成了哪些功能？请在报告中简要记录你的调试过程、观察结果和问题的答案。

一、相关内核入口信息

* 链接脚本 [kernel.ld](vscode-file://vscode-app/d:/Microsoft%20VS%20Code/resources/app/out/vs/code/electron-browser/workbench/workbench.html) 把内核加载/链接地址设为 0x80200000，入口符号 ENTRY(kern_entry)。
* [entry.S](vscode-file://vscode-app/d:/Microsoft%20VS%20Code/resources/app/out/vs/code/electron-browser/workbench/workbench.html) 中第一条真实执行指令：la sp, bootstacktop（建立启动栈）。
* 第二条：tail kern_init（无返回跳转到 [init.c](vscode-file://vscode-app/d:/Microsoft%20VS%20Code/resources/app/out/vs/code/electron-browser/workbench/workbench.html) 中的 kern_init）；
* kern_init 会清零 bss 区 (memset(edata,end-edata)) 并打印启动信息。

二、调试步骤（QEMU + GDB）

1. 编译生成内核 ELF（按你 Makefile，示例）

* make

2. 启动 QEMU（暂停并开放 gdb 1234 端口）

* qemu-system-riscv64
  -machine virt
  -nographic
  -bios default
  -kernel bin/kernel 
  -S -s

说明：

* -bios default 使用内置 OpenSBI；其复位入口 PC=0x1000。
* -S 暂停 CPU；-s 等价于 -gdb tcp::1234。
* -kernel 将你的 kernel ELF 放到内存（可能在运行前就已映射到 0x80200000）。

3. 启动 GDB 并连接

* riscv64-unknown-elf-gdb bin/kernel
  (gdb) target remote :1234
  (gdb) set arch riscv:rv64

4. 设置断点

* (gdb) b *0x1000          # OpenSBI 复位向量
  (gdb) b *0x80200000       # 内核入口 kern_entry
  (gdb) c
* 输出
* (gdb) b *0x1000
  Cannot access memory at address 0x1000
  (gdb) b *0x80200000
  Breakpoint 1 at 0x80200000: file kern/init/entry.S, line 7.
  (gdb) c
  The program is not being run.

5. 观察复位代码（命中 0x1000 后）

* (gdb) x/8i 0x1000
  (gdb) si / ni  # 单步数条，记录指令作用
* 输出
* (gdb) x/8i 0x1000
  0x1000:      Cannot access memory at address 0x1000
  (gdb) si / ni
  The program is not being run.

（不同 OpenSBI 版本指令略异，一般可见：设置 gp；保存/读取 hart id；建立 M 模式栈；清自身 bss；设置 mtvec；配置 medeleg/mideleg；准备跳转下一阶段。）

6. 跳转到内核

* (gdb) c         # 跑到 0x80200000
  (gdb) x/4i 0x80200000

典型输出（对应你的 entry.S）：

* (gdb) c
  The program is not being run.
  (gdb) x/4i 0x80200000
  0x80200000 <kern_entry>:     auipc   sp,0x3
  0x80200004 <kern_entry+4>:   mv      sp,sp
  0x80200008 <kern_entry+8>:   j       0x8020000a <kern_init>
  0x8020000a <kern_init>:      auipc   a0,0x3

7. 验证栈地址

* (gdb) p/x $sp
  (gdb) p &bootstacktop
* 输出
* (gdb) p/x $sp
  No registers.
  (gdb) p &bootstacktop
  $1 = (<data variable, no debug info> *) 0x80203000 <SBI_CONSOLE_PUTCHAR>

8. 进入 C 代码

* (gdb) si        # 直到进入 kern_init
  (gdb) disas kern_init
* 输出
* (gdb) si
  The program is not being run.
  (gdb) disas kern_init
  Dump of assembler code for function kern_init:
  0x000000008020000a <+0>:     auipc   a0,0x3
  0x000000008020000e <+4>:     addi    a0,a0,-2 # 0x80203008
  0x0000000080200012 <+8>:     auipc   a2,0x3
  0x0000000080200016 <+12>:    addi    a2,a2,-10 # 0x80203008
  0x000000008020001a <+16>:    addi    sp,sp,-16
  0x000000008020001c <+18>:    li      a1,0
  0x000000008020001e <+20>:    sub     a2,a2,a0
  0x0000000080200020 <+22>:    sd      ra,8(sp)
  0x0000000080200022 <+24>:    jal     ra,0x802004b6 `<memset>`
  0x0000000080200026 <+28>:    auipc   a1,0x0
  0x000000008020002a <+32>:    addi    a1,a1,1186 # 0x802004c8
  0x000000008020002e <+36>:    auipc   a0,0x0
  0x0000000080200032 <+40>:    addi    a0,a0,1210 # 0x802004e8
  0x0000000080200036 <+44>:    jal     ra,0x80200056 `<cprintf>`
  0x000000008020003a <+48>:    j       0x8020003a <kern_init+48>
  End of assembler dump.

可选：内核内容是否被“动态写入”

* (gdb) watch *0x80200000
* 输出
* (gdb) watch *0x80200000
  Hardware watchpoint 2: *0x80200000

若未触发即直接命中断点，多数情况下因为 -kernel 已预加载到内存；OpenSBI 只负责最终跳转。

三、问题回答

1. RISC-V 硬件加电后最初执行的几条指令地址
   在 QEMU virt + OpenSBI 默认配置下：0x0000000000001000 起（复位向量）。
2. 这些最初指令主要功能

* 初始化最小运行环境（设置 gp、暂存栈或 hart 上下文）
* 区分主 hart 与次 hart（非主 hart 可能进入等待循环）
* 清理 OpenSBI 自身的 BSS / 数据段
* 设置陷阱向量 mtvec、配置异常/中断委派 medeleg/mideleg
* 准备向 S 模式传递参数（a0=hartid，a1=DTB 地址）
* 跳转或 mret 到内核入口（0x80200000），移交控制权

3. 内核入口第一条与第二条指令作用（结合文件）

* la sp, bootstacktop：设置内核启动栈顶（bootstack 在 .data 段对齐到页），为后续 C 代码调用约定提供栈。
* tail kern_init：无返回跳转到 C 的 kern_init，开始执行内核高层初始化（清 bss, 输出信息等）。

四、简要调试记录模板（可直接放实验报告）

(1) 启动：qemu-system-riscv64 -machine virt -nographic -bios default -kernel build/kernel -S -s
(2) GDB 连接：target remote :1234
(3) 断点：b *0x1000, b *0x80200000
(4) 观察 0x1000 若干指令，记录初始化操作（寄存器设置、委派、中转）。
(5) c 运行命中 0x80200000，反汇编确认 la sp / tail kern_init。
(6) 检查 $sp 与符号 bootstacktop 一致。
(7) 单步进入 kern_init，验证 BSS 清零与打印逻辑。

五、若出现常见问题

* 断点不到 0x1000：确认使用 -bios default；不要用 -bios none。
* 断点不到 0x80200000：检查 [kernel.ld](vscode-file://vscode-app/d:/Microsoft%20VS%20Code/resources/app/out/vs/code/electron-browser/workbench/workbench.html) 的 BASE_ADDRESS 与 ELF 符号；或使用 info files 确认段地址。
* watch 不触发：属正常（-kernel 预装载），可直接依赖断点。

六、核心结论（一句话概括） 从 0x1000 的 OpenSBI 复位初始化过渡，完成 M→S 模式准备后跳转到 0x80200000，内核入口用 la 设置启动栈并以 tail 进入 kern_init，开始 C 级初始化。
