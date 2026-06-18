# 说明语句 `local_intr_save(intr_flag);....local_intr_restore(intr_flag);`是如何实现开关中断的？

1.宏定义分析

```c
#define local_intr_save(x) \
    do {                   \
        x = __intr_save(); \
    } while (0)

#define local_intr_restore(x) __intr_restore(x);
```

这两个宏分别调用了 __intr_save() 和 __intr_restore() 函数。
2.核心实现函数
__intr_save() 函数

```c
static inline bool __intr_save(void) {
    if (read_csr(sstatus) & SSTATUS_SIE) {  // 检查中断是否开启
        intr_disable();                      // 如果开启，则禁用中断
        return 1;                           // 返回1表示之前中断是开启的
    }
    return 0;                               // 返回0表示之前中断就是关闭的
}
```

__intr_restore() 函数

```c
static inline void __intr_restore(bool flag) {
    if (flag) {          // 如果flag为1（之前中断是开启的）
        intr_enable();   // 重新开启中断
    }
    // 如果flag为0，则不做任何操作，保持中断关闭状态
}
```

3.底层中断控制函数

```c
/* intr_enable - enable irq interrupt */
void intr_enable(void) { 
    set_csr(sstatus, SSTATUS_SIE);     // 设置sstatus寄存器的SIE位
}

/* intr_disable - disable irq interrupt */
void intr_disable(void) { 
    clear_csr(sstatus, SSTATUS_SIE);   // 清除sstatus寄存器的SIE位
}
```

4.RISC-V寄存器操作
read_csr(sstatus): 读取RISC-V的sstatus控制状态寄存器
set_csr(sstatus, SSTATUS_SIE): 设置sstatus寄存器的SIE（Supervisor Interrupt Enable）位
clear_csr(sstatus, SSTATUS_SIE): 清除sstatus寄存器的SIE位
SSTATUS_SIE: 这是一个常量，表示sstatus寄存器中的中断使能位

5.完整工作流程
保存并关闭中断：local_intr_save(intr_flag)

```
1. 读取sstatus寄存器，检查SIE位状态
2. 如果SIE=1（中断开启）：
   - 调用intr_disable()清除SIE位，禁用中断
   - 返回1，表示之前中断是开启的
3. 如果SIE=0（中断已关闭）：
   - 不做任何操作
   - 返回0，表示之前中断就是关闭的
4. 将返回值保存到intr_flag变量中
```

恢复中断状态：local_intr_restore(intr_flag)

```
1. 检查intr_flag的值
2. 如果intr_flag=1（之前中断是开启的）：
   - 调用intr_enable()设置SIE位，重新开启中断
3. 如果intr_flag=0（之前中断就是关闭的）：
   - 不做任何操作，保持中断关闭状态
```
