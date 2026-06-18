
# lab01

## 练习一: 理解内核启动中的程序入口操作

> 阅读 kern/init/entry.S内容代码，结合操作系统内核启动流程，说明指令 la sp, bootstacktop 完成了什么操作，目的是什么？ tail kern_init 完成了什么操作，目的是什么？
### **1. 指令 `la sp, bootstacktop`深入解析**

#### **1.1 指令功能与底层实现**

`la sp, bootstacktop`是 RISC-V 汇编中的**伪指令**，其作用是将 `bootstacktop`的地址加载到栈指针寄存器 `sp`（即 `x2`寄存器）。

- **伪指令扩展**：`la`会被汇编器转换为 `auipc`+ `addi`或 `lui`+ `addi`的组合，具体取决于地址范围。
- **栈指针初始化**：`sp`是 RISC-V 的栈指针寄存器（`x2`），其指向栈的**高地址**（栈向下增长）。

#### **1.2 执行前后栈内存布局**

##### **执行前**

- `sp`未初始化（可能是随机值或0）
- 内核栈空间 `bootstack`尚未被使用

##### **执行后**

```
内存地址空间布局（低地址 → 高地址）：
+------------------------+
|       bootstack        |  ← 栈底（低地址）
|------------------------|
|       ... (8KB) ...    |  ← 内核栈空间（KSTACKSIZE=8192）
|------------------------|
|    bootstacktop        |  ← 栈顶（高地址，sp指向此处）
+------------------------+
```

- **栈增长方向**：RISC-V 栈是**向下增长**的，即 `push`操作会减少 `sp`，`pop`操作会增加 `sp`。
- **对齐要求**：`bootstack`通过 `.align PGSHIFT`确保按 **4KB 页对齐**（避免跨页访问问题）。

#### **1.3 GDB 调试验证**

```
(gdb) b kern_entry       # 在 kern_entry 处设置断点
(gdb) c                  # 继续执行
(gdb) p/x $sp            # 查看 sp 初始值（可能是0或随机值）
(gdb) si                 # 单步执行 la sp, bootstacktop
(gdb) p/x $sp            # 现在 sp = bootstacktop 地址
(gdb) p/x bootstack      # 查看栈底地址
(gdb) p/x bootstacktop   # 查看栈顶地址
(gdb) p/x bootstacktop - bootstack  # 应输出 8192 (0x2000)
```

#### **1.4 初始化栈的目的**

1. **为函数调用提供栈空间**：C 语言函数调用依赖栈保存返回地址、局部变量等。
2. **确保内核执行环境正确**：栈指针必须在跳转到 C 代码前正确初始化。
3. **避免栈溢出**：8KB 的内核栈足够早期内核初始化使用。

------

### **2. 指令 `tail kern_init`深入解析**

#### **2.1 指令功能与底层实现**

`tail kern_init`是 RISC-V 的**尾调用（Tail Call）伪指令**，其等效于：

```
jal x0, kern_init  # 跳转到 kern_init，不保存返回地址
```

- **`jal`（Jump and Link）**： 通常用于函数调用，会保存返回地址到 `ra`（`x1`）。 但 `x0`是**零寄存器**，写入无效，因此不保存返回地址。
- **`tail`的作用**： 直接跳转到 `kern_init`，**不会返回**（无函数调用栈帧）。 优化方式：避免额外的 `ret`指令，节省栈空间。

#### **2.2 执行前后验证**

##### **执行前**

- 使用 GDB 获取 `kern_init`地址： `(gdb) p kern_init    # 输出类似 0x80200000`
- 检查当前 `pc`（程序计数器）： `(gdb) p/x $pc        # 当前位于 kern_entry`

##### **执行后**

- `pc`会跳转到 `kern_init`的地址： `(gdb) si             # 单步执行 tail kern_init (gdb) p/x $pc        # 现在 pc = kern_init 地址`

#### **2.3 跳转目的**

1. **从汇编过渡到 C 代码**： `kern_entry`是内核的**汇编入口**，`kern_init`是**C 语言入口**。 跳转后，内核进入 C 运行时环境。
2. **避免栈污染**： `tail`调用不会在栈上保存返回地址，保持栈干净。
3. **启动流程控制**： 由于 `kern_init`不会返回，后续执行完全由 C 代码控制。

------

### **3. 操作系统内核启动流程完整分析**

#### **3.1 内核启动阶段**

1. **Bootloader 加载内核**： 由 Bootloader（如 OpenSBI）加载内核到内存（如 `0x80200000`）。
2. **进入 `kern_entry`（汇编入口）**： 初始化栈指针 `sp`。 跳转到 `kern_init`。
3. **执行 `kern_init`（C 入口）**： 初始化内核数据结构（如内存管理、进程管理）。 打印启动信息（如 `"(THU.CST) os is loading ...\n"`）。 进入主循环或启动 shell。

#### **3.2 关键内存布局**

```
// memlayout.h
#define KSTACKPAGE 2       // 内核栈占 2 页（8KB）
#define KSTACKSIZE (PGSIZE * KSTACKPAGE)  // 8192
```

- **`bootstack`**：内核栈的起始地址（低地址）。
- **`bootstacktop`**：内核栈的结束地址（高地址，`sp`初始指向这里）。

#### **3.3 页对齐的重要性**

- **`.align PGSHIFT`**： 确保 `bootstack`按 **4KB 对齐**（`PGSHIFT=12`，即 `2^12=4096`）。 避免跨页访问，提高 MMU（内存管理单元）效率。
- **物理页管理**： 后续内核会建立页表，`bootstack`必须对齐以便正确映射。

------

### **4. 总结**

| **关键点**            | **说明**                                             |
| --------------------- | ---------------------------------------------------- |
| `la sp, bootstacktop` | 初始化栈指针，指向内核栈顶部（高地址）               |
| `tail kern_init`      | 尾调用跳转到 C 入口，不保存返回地址                  |
| 内核栈大小            | 8KB（2页），按 4KB 对齐                              |
| 栈增长方向            | 向下增长（push 减少 `sp`，pop 增加 `sp`）            |
| 启动流程              | Bootloader → `kern_entry`（汇编） → `kern_init`（C） |

通过 `entry.S`的这两条关键指令，内核完成了**栈初始化**和**C 环境跳转**，为后续操作系统的运行奠定了坚实基础。
## 练习二: 使用GDB验证启动流程

> 为了熟悉使用 QEMU 和 GDB 的调试方法，请使用 GDB 跟踪 QEMU 模拟的 RISC-V 从加电开始，直到执行内核第一条指令（跳转到 0x80200000）的整个过程。通过调试，请思考并回答：RISC-V 硬件加电后最初执行的几条指令位于什么地址？它们主要完成了哪些功能？请在报告中简要记录你的调试过程、观察结果和问题的答案。

我们从代码执行角度来观察整个启动流程，首先我们启动两个终端窗口，分别在项目lab1目录下执行两个命令

```bash
# 窗口1
make debug
# 窗口2
make gdb
```

启动gdb调试器的同时，我们给qemu平台也通上了电，我们此时能够观察到，我们gdb的开始调试的程序计数器来到地址0x1000：

```gdb
i r pc #查看指定寄存器的状态
```

我们观察此时以及将要执行的一些指令：

```gdb
x/16i 0x1000 # 内存地址中将机器码转义成Risc-v的命令格式
```

可以看到即将执行的位置上：

![alt text](image.png)

+ 在`a1`寄存器中存储了`t0`寄存器的值加上十进制下的32，值为`0x1020`
+ 读取 CSR mhartid（硬件线程 ID）到寄存器 a0，值为`0`
+ 将地址`0x1000`偏移24个字节后的位置，也就是`0x1018`地址上的内容写入寄存器`t0`，值为`0x80000000`
+ 最后跳转到`t0`寄存器指定的地址上

![alt text](image-1.png)

根据我们所学的知识，我们能够知道，此时我们跳转到了OpenSBI在内存中的位置，并且我们将权限转移给OpenSBI去执行设备初始化的事宜。

至此，问题的答案已经完毕，我们继续调试
---

根据老师的提示，我们在0x80200000设置硬件断点，观测这个内存位置是否发生了变化，如果发生了变化，我们能够发现的现象就是：**程序中断**。

![alt text](image-2.png)

我们执行`c`继续执行到终端处：

![alt text](image-3.png)

我们发现内核一下子执行完了，并没有在内核第一行代码处中断执行，所以我们知道，内存并没有发生变化。

于是我们重新执行Qemu，在OpenSBI执行之前，我们查看`0x80200000`地址上的内容：

![在OpenSBI执行之前内存上的内容](image-4.png)

我们发现`kern_entry`这样的内核代码已经放在内存中了。

+ **实验结论1**: OpenSBI不具有把操作系统内核加载到内存，Qemu已经把内核代码加载到内存中了，在任何代码执行之前。

我们首先在OpenSBI的第一行指令处`0x80000000`和Ucore第一行指令处打断点：

```gdb
b *0x80000000
b *0x80200000
```

执行第一次`c`，执行到OpenSBI之前，记录所有寄存器信息。

执行第二次`c`，执行到Ucore之前，记录所有寄存器信息，然后我们能够发现终端界面打印出：

![终端打印出OpenSBI界面](image-5.png)

我们根据打印出来的信息，其实就能够知道OpenSBI做了哪些事情！

```txt
Platform Name          : QEMU Virt Machine
Platform HART Features : RV64ACDFIMSU
Platform Max HARTs     : 8
Current Hart           : 0
Firmware Base          : 0x80000000
Firmware Size          : 112 KB
Runtime SBI Version    : 0.1

PMP0: 0x0000000080000000-0x000000008001ffff (A)
PMP1: 0x0000000000000000-0xffffffffffffffff (A,R,W,X)
```

这告诉我们：

1. 当前运行的平台信息（QEMU 模拟环境）；
2. 当前 CPU 的特性（支持哪些扩展）；
3. 固件的加载位置和大小；
4. 已初始化的物理内存保护区；

然后，我们打印出来所有的寄存器的信息：

![OpenSBI执行后的图片](image-6.png)

对比来看，我们能够发现`ra`,`sp`，`t0`寄存器的值都发生了变化：

| 寄存器         | 名称    | 值          | 解释                                                   |
| ----------- | ----- | ---------- | ---------------------------------------------------- |
| **t0** | 临时寄存器 | 0x80200000 |  **关键：Linux 内核入口地址**。OpenSBI 最后 `jr t0` 就是跳转到这里执行。 |
| **a0** | 第一个函数参数 | 0x0        | 按 RISC-V Linux 启动规范：`a0 = hartid`（当前硬件线程号）。此处为 0，表示主核。|
| **ra** | return address | 0x80000a02 | 返回地址，当前在 OpenSBI 内部。之后 `jr t0` 跳转内核后不再使用。               |
| **sp** | stack pointer  | 0x8001bd80 | 栈顶指针，指向 OpenSBI 的机器态栈区。此时仍是 M 模式栈。Linux 内核接管后会重新设置自己的栈。 |

+ **实验结论2**：OpenSBI完成的事情如下：

| 阶段    | OpenSBI 的主要任务                   |
| ----- | ------------------------------- |
| 启动初始化 | 设置寄存器、内存、串口、中断、hart             |
| 接口提供  | 实现 SBI 调用 (定时器 / 中断 / 输出 / IPI) |
| 启动 OS | 跳转到 0x80200000（或其他内核地址）         |
| 运行时服务 | 持续响应 Linux 的 SBI 调用             |

## 知识点整理

### 知识点一：Qemu模拟器启动流程

> Qemu是什么？
> 一直都在使用Qemu，我们未必真正了解Qemu是什么，Qemu全称 Quick Emulator，开源的机器模拟器和虚拟化软件，通过动态二进制转换技术实现平台虚拟化。我们知道它有两种运载模式[^1]：
> + **全系统仿真-System Mode**：能够在任意支持的架构上为任何机器运行一个完整的操作系统
> + **用户模式仿真-User Mode**：能够在任意支持的架构上为另一个linux/BSD运行程序

> 那Qemu的核心技术是什么？
> 毫无疑问是**动态二进制转换技术**，和编译器工作原理很相近，针对虚拟对象的代码，Qe先翻译成TCG中间代码，最后再将中间代码翻译成宿主操作系统架构的代码。

Qemu模拟器启动包括Risc-V接电，到OpenSBI固件初始化并加载内核到`0x80200000`内存地址上，最后跳转至操作系统内核的第一条代码。

以上过程有几个问题需要解决，**就是硬件如何知道内核在哪里？又是如何装入内核？**

#### OS 原理

> 定义[^2]:
> 装入内核以启动计算机的过程称之为引导系统。
> 引导程序能够定位内核并将其装入内存，开始执行。

当CPU被加电或者重新启动，具有预先定义内存位置的指令寄存器被重新装载，并在此开始执行。这个位置是初始引导程序的所在。

> 须知[^2]:**所有形式的ROM都是固件**，它们的特征介于软件和硬件之间。固件存在的问题是在此执行代码速度比RAM慢，并且相对较贵。

对于大型的操作系统（例如Windows，MacOS），引导程序被存储在固件中，而操作系统保存在磁盘上。此时,引导程序运行诊断程序,它具有能够从磁盘固定位置(0区块)读取终块信息到内存的代码,并从引导块执行代码。存储在引导块的程序多半足够复杂,可以将一个完整的操作系统装载到内存并开始执行。更为典型的是,代码很简单(适合于单磁盘区块),仅仅知道在磁盘上的地址以及引导程序余下的长度信息。所有这些磁盘绑定的引引导程序和操作系统本身可以通过向磁盘写入新的版本,从而很容易地进行改变。具有引导分区磁盘被称为引导磁盘或系统磁盘。
既然完全的引导程序已被装入,它可以扫描文件系统以找到操作系统内核,将之装入
内存,启动并执行。只有到了这个时候才能说系统开始运行了。

#### 实验知识

在我们Qemu模拟的Risc-V计算机中，我们的引导程序称之为“bootloader”，具体而言，是OpenSBI。

启动流程的第一步，进行硬件初始化和固件启动的操作。下面一小段固件代码（MROM），首先初始化两个寄存器的值，并且将CPU控制权转移给存在`0x80000000`内存地址的OpenSBI引导程序。

```asm
 0x1000:      auipc   t0,0x0
 0x1004:      addi    a1,t0,32
 0x1008:      csrr    a0,mhartid
 0x100c:      ld      t0,24(t0)
 0x1010:      jr      t0
```

第二步，OpenSBI在M特权模式下完成处理器环境的初始化，设置寄存器、内存、串口、中断、hart等等。接着启动SBI的各种系统调用接口，提供用户能在S模式下能够调用的系统设备的功能。完成以上的初始化任务后，我们OpenSBI就会将CPU控制权转移给操作系统，并且真正开始执行操作系统的第一行代码。

> 在现有的ucore中，**操作系统的加载实际上是由QEMU来完成**，这和OS原理知识很不相同，在 Qemu 开始执行任何指令之前，首先两个文件将被加载到 Qemu 的物理内存中：即作为 bootloader 的 OpenSBI.bin 被加载到物理内存以物理地址 `0x80000000` 开头的区域上，同时内核镜像 os.bin 被加载到以物理地址 `0x80200000` 开头的区域上。

### 知识点二：生成内核镜像的过程

在Makefile中，内核镜像的生成过程是从交叉编译完链接库开始的，分为几个阶段。

首先是链接准备阶段，如下的代码块所示：

```makefile
KINCLUDE	+= kern/debug/ \
			   kern/driver/ \
			   kern/trap/ \
			   kern/libs/\
			   kern/mm/ \
			   kern/arch/

KSRCDIR		+= kern/init \
			   kern/debug \
			   kern/libs \
			   kern/driver \
			   kern/trap \
			   kern/mm

KCFLAGS		+= $(addprefix -I,$(KINCLUDE))
$(call add_files_cc,$(call listf_cc,$(KSRCDIR)),kernel,$(KCFLAGS))
```

在此处`KINCLUDE` `KSRCDIR` `KCFLAGS`分别载入了kernel内核专属头文件搜索目录、源码目录、专属 CFLAGS。`KINCLUDE`是所需的头文件的搜索目录，`KSRCDIR`是内核源文件的搜索目录，`KCFLAGS+= $(addprefix -I,$(KINCLUDE))`的含义是给 `KINCLUDE` 里的每个目录前面加 `-I`，使得编译内核源文件时，GCC 就会去这些目录里找 `.h` 文件，实现内核私有头文件搜索路径。`$(call add_files_cc,$(call listf_cc,$(KSRCDIR)),kernel,$(KCFLAGS))`是为了调用`add_files_cc`函数，这个函数来源于前面一条指令`add_files_cc = $(call add_files,$(1),$(CC),$(CFLAGS) $(3),$(2),$(4))`为的是把一批源文件按“交叉编译”加入某个 包中，而这里就是把内核所有 `.c`/`.S` 文件编译成` .o`，并归到 kernel 包中，实现内核文件的编译环节。

接着就是将`.o`文件转为ELF文件的链接阶段，如下代码所示：

```makefile
KOBJS	= $(call read_packet,kernel libs)

# create kernel target
kernel = $(call totarget,kernel)

$(kernel): tools/kernel.ld

$(kernel): $(KOBJS)
	@echo + ld $@
	$(V)$(LD) $(LDFLAGS) -T tools/kernel.ld -o $@ $(KOBJS)
	@$(OBJDUMP) -S $@ > $(call asmfile,kernel)
	@$(OBJDUMP) -t $@ | $(SED) '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $(call symfile,kernel)

$(call create_target,kernel)#加入 TARGETS 列表
```

在此处`KOBJS`是通过`read_packet`函数取出 kernel 和 libs 两个包内所有 .o 文件名形成列表来准备后续链接的，`read_packet`函数是在`tools/function.mk`文件中定义的一个接口。接下来`kernel`调用的`totarget`也是`tools/function.mk`定义的一个函数，它可以给短名字加前缀 `bin/`，得到最终可执行文件路径，此处就是将kernel变为`bin/kernel`，接着`$(kernel)`是一个条件的代码块，`tools/kernel.ld`验证链接所需脚本存在。`$(KOBJS)`的意思是只有存在`.o`文件比`bin/kernel`新时为真，两者都为真的时候执行链接。`@echo + ld `中@是抑制命令本身回显，终端只打印`+ ld bin/kernel`。接着是真正的链接指令`$(V)$(LD) $(LDFLAGS) -T tools/kernel.ld -o $@ $(KOBJS)`，这条指令是将取出的文件进行不回显链接，用的链接器LD是riscv64-unknown-elf-ld，选项LDFLAGS中有`-m elf64lriscv`是说明输出文件格式采用 64 位 RISC-V 的 ELF 规范，`-nostdlib`说明不要自动链接宿主机的启动文件和标准库，`--gc-sections`的作用是只要某个函数或数据段在最终程序里没有任何引用，就把它从输出文件里剔除，以减小镜像体积。用自定义脚本`kernel.ld`安排段地址（`kernel.ld`文件中有`BASE_ADDRESS = 0x80200000`这也证明了内核载入的起始地址确实从`0x80200000`开始），接着`-o`是把所有 `.o `文件合成一个 ELF 格式的内核映像，而到这一步我们就获得了elf格式的内核映像。而后面两个指令只是生成一份反汇编和一份符号表，并在最后将kernel作为最终文件加入 TARGETS 列表。

接着是文件转换阶段，将elf文件转为纯二进制文件，代码就如下几步：

```makefile
UCOREIMG	:= $(call totarget,ucore.img)#裸机镜像文件名：bin/ucore.img


$(UCOREIMG): $(kernel)
	$(OBJCOPY) $(kernel) --strip-all -O binary $@

$(call create_target,ucore.img)
```

在此处先是一个裸机镜像的名称初始化为`bin/ucore.img`，接着`$(kernel)`表示只有 `bin/kernel` 这个 ELF 文件存在且被更新时才执行下面这条代码`$(OBJCOPY) $(kernel) --strip-all -O binary $@`，这个代码就是用 objcopy 把 ELF 格式的 kernel 转成纯二进制bin，得到可直接被 QEMU -device loader 加载的 ucore.img，也就是真正可以被加载的内核镜像诞生了，最后也是加入 TARGETS 列表。

最后是内核镜像加载阶段，代码如下：

```makefile
.PHONY: qemu 
qemu: $(UCOREIMG) $(SWAPIMG) $(SFSIMG)
#	$(V)$(QEMU) -kernel $(UCOREIMG) -nographic
	$(V)$(QEMU) \
		-machine virt \
		-nographic \
		-bios default \
		-device loader,file=$(UCOREIMG),addr=0x80200000
```

这里表示当执行的命令是`make qemu`时就判断镜像是不是最新的，再用 QEMU virt 机器模型启动，把裸镜像加载到物理地址 0x80200000。

### 知识点三：格式化输出字符串函数构建过程

内核期望调用一个类似标准库 printf 的格式化输出函数 cprintf。然而，在操作系统内核自身尚未成型之时，我们无法依赖任何现成的运行时库。所以要从底层一步步构建。

首先QEMU 内置的 OpenSBI 固件为我们提供了一个最原始的“输出一个字符”的接口，所以我们要通过 `ecall` 调用 `SBI` 服务，使得我们实现越权调用接口。sbi.c文件实现的就是这个事情，如下面经过删减的代码所示：

```c
uint64_t SBI_SET_TIMER = 0;
uint64_t SBI_CONSOLE_PUTCHAR = 1; 
uint64_t sbi_call(uint64_t sbi_type, uint64_t arg0, uint64_t arg1, uint64_t arg2) {
    uint64_t ret_val;
    __asm__ volatile (
        "mv x17, %[sbi_type]\n"
        "mv x10, %[arg0]\n"
        "mv x11, %[arg1]\n"
        "mv x12, %[arg2]\n"
        "ecall\n"
        "mv %[ret_val], x10"
        : [ret_val] "=r" (ret_val)
        : [sbi_type] "r" (sbi_type), [arg0] "r" (arg0), [arg1] "r" (arg1), [arg2] "r" (arg2)
        : "memory"
    );
    return ret_val;
}

void sbi_console_putchar(unsigned char ch) {
    sbi_call(SBI_CONSOLE_PUTCHAR, ch, 0, 0);
}

void sbi_set_timer(unsigned long long stime_value) {
    sbi_call(SBI_SET_TIMER, stime_value, 0, 0);
}
```



在此处`sbi_call`通过内联汇编实现ecall指令调用，而第一个参数的不同则完成不同的工作，当参数为0时就是设置定时器，参数为1时就是输出一个字符，这样我们就可通过调用c语言函数sbi_console_putchar()来实现输出一个字符了。

接着是`console.c`文件，它非常简单，完成的是一个二次封装，就是外面再套个函数调用`sbi_console_putchar()`，如下代码所示：

```c
void cons_putc(int c) { sbi_console_putchar((unsigned char)c); }
```

`console.c`通过一个`cons_putc`实现了`sbi_console_putchar()`的二次封装。

接着则要探究一下`printfmt.c`文件，它主要是实现字符串输出时格式化的部分，核心代码如下所示：

```c
void
printfmt(void (*putch)(int, void*), void *putdat, const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vprintfmt(putch, putdat, fmt, ap);
    va_end(ap);
}
void
vprintfmt(void (*putch)(int, void*), void *putdat, const char *fmt, va_list ap) {
    register const char *p;
    register int ch, err;
    unsigned long long num;
    int base, width, precision, lflag, altflag;

    while (1) {
        while ((ch = *(unsigned char *)fmt ++) != '%') {
            if (ch == '\0') {
                return;
            }
            putch(ch, putdat);
        }

        // Process a %-escape sequence
        char padc = ' ';
        width = precision = -1;
        lflag = altflag = 0;

    reswitch:
        switch (ch = *(unsigned char *)fmt ++) {

        // 对不同情况调用不同函数或直接输出
        ...
            
        }
    }
}
```

`printfmt`函数就是为了封装`vprintfmt`函数的，而格式化的真正过程在`vprintfmt`处，先是一个循环，使普通字符直接输出，而对于% 开头的格式符则用一个switch分别处理，处理方式和涉及函数如下表所示：

| 格式符 | 含义               | 处理方式                   |
| ------ | ------------------ | -------------------------- |
| `%d`   | 十进制有符号整数   | `getint()` + `printnum()`  |
| `%u`   | 十进制无符号整数   | `getuint()` + `printnum()` |
| `%x`   | 十六进制无符号整数 | `getuint()` + `printnum()` |
| `%o`   | 八进制无符号整数   | `getuint()` + `printnum()` |
| `%p`   | 指针地址           | 输出 `0x` + 十六进制       |
| `%s`   | 字符串             | 逐字符输出，支持精度控制   |
| `%c`   | 单个字符           | 直接 `putch`               |
| `%e`   | 错误码（自定义）   | 查表 `error_string[]`      |
| `%%`   | 输出 `%`           | 直接 `putch('%')`          |

这样我们就将格式化处理部分完善了，接着就是最后的结合封装，涉及的文件就是`stdio.c`文件，如下代码所示：

```c
static void cputch(int c, int *cnt) {
    cons_putc(c);
    (*cnt)++;
}
int vcprintf(const char *fmt, va_list ap) {
    int cnt = 0;
    vprintfmt((void *)cputch, &cnt, fmt, ap);
    return cnt;
}
int cprintf(const char *fmt, ...) {
    va_list ap;
    int cnt;
    va_start(ap, fmt);
    cnt = vcprintf(fmt, ap);
    va_end(ap);
    return cnt;
}

```



通过调用`cputch`函数，实际上就是调用console.c中的cons_putc实现输出单个字符，并且多了一个变量值递增，为后续封装中由单个字符变成字符串做准备。接着`cputch`函数通过结合`printfmt.c`中的`vprintfmt`实现格式化输出，`vprintfmt`因为有循环会反复调用`cputch`函数，进而可以输出带有格式化输出功能的字符串，整体封装为`vcprintf`函数，最后再封装好可变参数列表的初始化和清理就实现了cprintf()函数，实现了格式化输出字符串。

## 参考文献

[^1]: Tian Fengshou, Qemu入门指南, CSDN, https://blog.csdn.net/fontthrone/article/details/104157859

[^2]: Abraham SilberschatzPet, er B. Galvin, Greg Gagne, 操作系统概念（第七版）, 高等教育出版社，2009