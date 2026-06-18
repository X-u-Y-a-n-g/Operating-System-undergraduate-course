## Challenge3
### 核心思路：由固件或引导程序向操作系统传递内存布局信息

操作系统内核自身不会直接去“扫描”内存，因为盲目的读取或写入未知的内存地址可能访问到内存映射的设备寄存器，导致不可预知的行为（例如修改硬件状态、造成系统挂起）。因此，获取内存信息必须通过安全、标准化的接口。

### 方法一：使用 BIOS 中断调用（传统 x86 架构，实模式）

{[如何从硬件获得内存布局(E820)_bios e820-CSDN博客](https://blog.csdn.net/Oliverlyn/article/details/107435713)}

{[IBM i PDF 文件和手册 - IBM 文档](https://www.ibm.com/docs/zh/i/7.5.0?topic=documentation-pdf-files-manuals)}

在 x86 系统启动的早期阶段（实模式），操作系统可以利用 BIOS 提供的中断服务来获取内存信息。

* **关键中断：** `INT 0x15, AX=0xE820`- 这是最强大和最标准的方法。
* **工作原理：**

  1. 操作系统在实模式下反复调用 `INT 0x15, AX=0xE820`。
  2. 每次调用，BIOS 都会返回一个“地址范围描述符”结构体。
  3. 这个结构体描述一块物理地址范围的**起始地址、长度和类型**。
* **内存类型至关重要：**

  * **可用内存（Available）：** 操作系统可以自由使用的普通内存。
  * **保留内存（Reserved）：** 被硬件或固件使用，OS 不能使用（如 BIOS ROM, ACPI 表等）。
  * **ACPI 可回收内存（ACPI Reclaim）：** OS 启动后可以回收利用的内存（如存放 ACPI 表的区域）。
  * **不良内存（Bad Memory）：** 有硬件故障的内存，必须避免使用。
* **优点：** 在传统 BIOS 系统上广泛支持，信息详细准确。
* **缺点：** 仅适用于 x86 实模式，不适用于 UEFI 启动或非 x86 架构。

### 方法二：解析 UEFI 配置表（现代 UEFI 架构，长模式）

{[Specifications | Unified Extensible Firmware Interface Forum](https://uefi.org/specifications)}

对于使用 UEFI 启动的系统，引导过程更加标准化。UEFI 引导程序会加载 OS 内核，并传递一个称为“系统表”的数据结构。

* **关键数据结构：** **EFI_CONFIGURATION_TABLE**。
* **工作原理：**

  1. UEFI 固件在启动过程中已经探测了系统的硬件拓扑，包括内存映射。
  2. 它将完整的内存映射信息保存在一个或多个称为“配置表”的数据结构中。
  3. 最重要的一个是 **ACPI 表**，特别是其中的**系统资源关联表（SRAT, System Resource Affinity Table）** 和**系统地址映射接口表（SLIT, System Locality Distance Information Table）**，但对于基本内存范围，核心是 **EFI_MEMORY_DESCRIPTOR**。
  4. 操作系统内核被 UEFI 引导程序加载后，可以直接从 UEFI 系统表中找到指向这些配置表的指针。
  5. 内核解析这些表，即可获得完整的物理内存布局，包括可用和保留区域。
* **优点：** 是现代 64 位系统的标准方法，支持复杂的内存结构（如 NUMA），与架构无关（x86, ARM, RISC-V 都适用）。
* **缺点：** 需要操作系统内核包含 UEFI 规范和数据结构的解析代码。

### 方法三：通过设备树（Device Tree, DTB），常用于 RISC-V 和 ARM

{[Sunrisepeak/devicetree-specification-chinese: 设备树规范文档(DTS) 中文版（翻译中-粗翻）](https://github.com/Sunrisepeak/devicetree-specification-chinese)}

在嵌入式系统或 RISC-V、ARM 等架构中，通常没有像 BIOS 这样的复杂固件。硬件信息被静态地定义在一个叫做**设备树（Device Tree Blob, DTB）** 的数据文件中。

* **关键节点：** **`/memory`节点**。
* **工作原理：**

  1. 硬件厂商或板卡支持包（BSP）会为特定的硬件平台创建一个 `.dts`（设备树源文件）。
  2. 在这个文件中，使用 `memory`节点明确地列出系统上可用的物理内存范围。

     ```
     / {
         // ...
         memory@80000000 { // 内存起始地址 0x80000000
             device_type = "memory";
             reg = <0x0 0x80000000 0x0 0x80000000>; // 起始地址，长度 (2GB)
         };
     };
     ```
  3. 这个源文件被编译成二进制的 `.dtb`文件。
  4. 引导程序（如 U-Boot）在启动内核时，将 DTB 的地址传递给操作系统内核。
  5. 内核启动时，解析 DTB，找到 `memory`节点，从而获知可用的物理内存范围。
* **优点：** 简单、高效、与固件复杂性解耦，是嵌入式系统的实际标准。
* **缺点：** 内存信息是静态定义的，不如 BIOS/UEFI 那样可以动态探测。

### 方法四：通过 ACPI 表（与 UEFI 协同工作）

{[Advanced Configuration and Power Interface (ACPI) Specification — ACPI Specification 6.4 documentation](https://uefi.org/htmlspecs/ACPI_Spec_6_4_html/)}

ACPI 是操作系统进行电源管理和配置的高级接口。它的表格中也包含了系统的内存映射信息。

* **关键表格：**

  * **RSDP（Root System Description Pointer）：** 指向其他 ACPI 表的根指针。
  * **RSDT/XSDT（Root/Extended System Description Table）：** 包含指向其他系统描述表（如 MADT, FADT, SRAT）的指针。
* **工作原理：** OS 内核通过 UEFI 系统表或 BIOS 中的 RSDP 签名找到 RSDP，然后遍历 ACPI 表树，从相关表格（如 SRAT 定义了 NUMA 内存区域）中获取内存信息。这通常作为对 UEFI 内存映射的补充，用于处理更复杂的系统拓扑。

### 总结

一个健壮的操作系统通常会**组合使用多种方法**，并根据启动环境（是传统 BIOS 还是 UEFI，是否有设备树）来选择最优路径。

例如，一个现代的 x86_64 Linux 内核：

1. 如果以 UEFI 方式启动，它会优先使用 **UEFI 内存映射**。
2. 如果以传统 BIOS 方式启动，它会回退到使用 **INT 0x15,E820**。
3. 在启动后期，它会再解析 **ACPI** 表来获取更详细的 NUMA 拓扑等信息。

而对于一个 RISC-V 平台上的操作系统，它几乎总是通过解析引导程序（如 OpenSBI）传递的**设备树**来获取最基础的物理内存范围。
