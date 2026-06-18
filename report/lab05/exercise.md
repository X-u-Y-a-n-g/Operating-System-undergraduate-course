## EXERCISE 1

#### icode

trapframe 设置（第6步）：先保存原 sstatus，清零 tf，再设
tf->gpr.sp = USTACKTOP（用户栈顶）
tf->epc = elf->e_entry（ELF 入口）
tf->status = (sstatus & ~(SSTATUS_SPP | SSTATUS_SIE)) | SSTATUS_SPIE，即 SPP=0 让 sret 返回 U 模式，清 SIE，置 SPIE 让返回后开中断。这样 sret 会跳到用户入口，使用用户栈。

#### 从进程变为 RUNNING 到执行用户第一条指令的过程

调度器选中该进程，切换 current、切到它的内核栈，switch_to 恢复其内核上下文。
回到该进程陷入内核的返回路径，按 trapframe 恢复 sepc、sstatus、sp 等。
执行 sret：硬件根据 tf 中的 epc/sp/status 切到 U 模式，PC=ELF 入口，SP=用户栈顶，中断状态按 SPIE 生效；随后 CPU 取指并执行用户程序第一条指令。

## EXERCISE 2

#### copy_range 实现要点

##### 普通实现

按页遍历 [start,end)，用 get_pte(from, start, 0) 找父页表项，未映射页跳过；为子进程用 get_pte(to, start, 1) 确保存在页表；抽取父 PTE 的 PTE_USER 权限；alloc_page 为子分配新物理页，用 page2kva 得到源/目的内核地址，memcpy 复制一整页，然后用 page_insert(to, npage, start, perm) 建立子映射。成功则前进一页，出错返回 -E_NO_MEM 或 page_insert 的错误码。
权限保持与父一致（R/W/X/U/V），不共享物理页，不做写时复制；父映射不变。

##### 结合COW的实现

逐页遍历待复制区间，对齐 start/end，用 get_pte/get_pde 在子进程页表中按需分配中间页表。若源页未映射或无效则跳过；若超出用户空间则报错返回。取到源 PTE，判断权限；若包含可写/脏权限则把源/目的都改成只读 COW：清 PTE_W，置 PTE_COW（实验里通常定义的标志），并保持 PTE_U|PTE_V。在子页表中写入同一物理页的 PTE（物理页号相同），权限与修改后的源一致。对共享的物理页调用 page_ref_inc(page) 增加引用计数。若源页本来只读（无写标志），直接在子页表写同物理页的 PTE（只读、U、V、X/R 按原样），同样增加引用计数。最后更新父进程源 PTE 使其只读+COW（如果原来可写），以保证父/子第一次写入时触发缺页中断完成真正拷贝。返回 0 成功，出错时释放已分配的页表页并返回错误码。

## EXERCISE 3

#### fork 流程（用户→内核→返回）

用户态：调用 fork() 封装，触发 ecall/syscall。
内核态：陷入 sys_fork，分配并初始化子 proc_struct，复制/建立内核栈、trapframe，调用 do_fork → 分配 pid，复制/复制映射（COW）用户页表 copy_range，设子 trapframe 让返回值为 0，加入就绪队列。
返回用户态：通过 sret/iret 回到父进程，父得到子 pid，子在首次调度运行时从内核返回到用户态，返回值为 0。

#### exec 流程

用户态：execve 调用 → syscall。
内核态：sys_exec 调 do_execve，销毁旧地址空间，load_icode 重建 mm/页表，映射 ELF 段、建立用户栈，设置 trapframe（epc=entry，sp=USTACKTOP，status 切到 U）。
返回用户态：sret 跳到新程序入口，继续在用户态执行新程序；返回值若成功通常在新程序里不会用到（失败才回老栈）。

#### wait 流程

用户态：wait(pid/status) → syscall。
内核态：sys_wait 调 do_wait，查找子进程状态；若子未退出则当前进程睡眠阻塞，切换走；子 exit 时唤醒等待者。若找到僵尸子，回收资源，返回其 pid/退出码。
返回用户态：sret 回用户态，wait 返回被回收子 pid（或 -1）。

#### exit 流程

用户态：调用 exit(status) 或 main 返回。
内核态：sys_exit 调 do_exit，关闭文件、释放内存、撤销 mm/页表、设置状态为 ZOMBIE，记录退出码，唤醒父进程，调度切换，永不返回用户态。
返回用户态：无（进程终止）。
用户/内核交错与返回

由 ecall/中断/异常从用户态陷入内核，保存 trapframe。内核完成对应逻辑后，通过 sret/iret 恢复 trapframe，设置返回值到寄存器（如 a0/rax），使用户态继续执行。阻塞/调度则在内核切换到其他进程，直到再次被调度并 sret 回用户态。

#### 生命周期（字符图示）

    alloc_proc()
                	     		       ↓
              	    		  PROC_UNINIT
           	          		       ↓
       		      proc_init()/wakeup_proc()
         	    			       ↓
         	 	          PROC_RUNNABLE
           			               ↓
    ┌───── schedule()/interrupt ─────┐
    ↓                                							 ↓
运行中                              					PROC_SLEEPING
    ↓                                							 ↑
系统调用/异常                      						 │
    ↓                              								 │
进入内核态                 					            wakeup_proc()
    ↓                           						 		 │
do_fork/exec/wait/exit         			 	         │
    ↓                               							         │
返回用户态   ────────────────┘
    ↓
do_exit()
    ↓
PROC_ZOMBIE
    ↓
do_wait()清理
    ↓
进程终止
