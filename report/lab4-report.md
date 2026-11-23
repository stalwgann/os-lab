# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 4 进程管理（RISC-V uCore 页表维护与内核线程） |
| **小组成员** | 2411127-王淦 |
| **完成日期** | 2026-11-21 |

---

## 一、实验目的

1. 理解 Sv39 三级页表的地址转换过程，实现 4 KiB 页映射的建立、权限更新、替换和删除。
2. 掌握页表项、物理页引用计数与 TLB 缓存之间的关系，验证同一物理页可以被多个虚拟页正确访问。
3. 理解进程控制块、内核栈、切换上下文和 Trap frame 的分工，完成 `idleproc`、`initproc` 的初始化。
4. 实现内核线程的调度和切换，追踪新线程从第一次获得 CPU 到进入 `init_main()` 的完整路径。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 
|------|------------|----------
| 2411127-王淦 | ChatGPT  | ChatGPT6.2Sol 

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

内核先解决“CPU 启用分页后如何继续取指”，再解决“怎样让 CPU 执行另一条已经准备好的线程”。启动汇编先在 `satp` 中选择 Sv39 和根页表。此时 PC 仍在低地址处，靠临时恒等映射继续执行，直到跳到内核的高虚拟地址。进入 `kern_init()` 后，内核初始化物理页分配器、校验映射操作、设置 Trap 入口，并自检 VMA 管理。随后才创建和调度内核线程。

```text
kern_entry → 写 satp → 跳到高虚拟地址 → kern_init
kern_init → pmm_init → pic_init / idt_init → vmm_init → proc_init
proc_init → 登记 idleproc → kernel_thread → do_fork → initproc 就绪
kern_init → clock_init → intr_enable → cpu_idle → schedule
schedule → proc_run → switch_to → forkret → forkrets → __trapret
__trapret → RESTORE_ALL → sret → kernel_thread_entry → init_main
```

`proc_init()` 返回时，`initproc` 的 PCB、内核栈和初始现场已经建立，CPU 仍在执行 `idleproc`。到 `cpu_idle()` 发现调度请求后，`schedule()` 才选中它。随后 `switch_to()` 保存旧线程的寄存器，装入新线程的寄存器。终端打印出 `Hello world!!`，说明这条执行流已经成功进入 `init_main()`。

### 3.2 功能的逐步实现

1. **迁移 Lab2 和 Lab3。**保留 Lab4 框架的接口，接入 Lab2 的物理页管理与 Best-Fit，移植 Lab3 的 Trap 入口、恢复和中断异常分支。保留 Lab4 的 `forkrets`，移除 Lab3 时钟分支按次数自动关机的设定。迁移记录对应 `b7ee55c`。
2. **实现映射维护。**以表项、引用和 TLB 一致为规格，完成映射更新和删除，补齐启动过渡及中间页表分配回滚。对应 `0d46e89`。
3. **创建内核线程。**先登记已经在运行的 `idleproc`，再为 `initproc` 分配 PCB 和内核栈、填写启动现场并置为可运行。对应 `5de3806`。
4. **实现调度和切换。**在链表中选择可运行线程，完成寄存器切换，再用普通 QEMU 启动和课程测试验证两条执行路径。对应 `2f467eb`，评分运行方式的兼容修复对应 `2826901`。

---

## 四、实验内容与实现

### 功能模块：虚拟内存页操作

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现/修改的函数：**

```c
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
void page_remove(pde_t *pgdir, uintptr_t la);
```

`page_insert()` 根据根表 `pgdir` 和虚拟地址 `la` 调用 `get_pte(..., 1)`，得到末级 PTE 的地址。沿途缺少下级表时可以分配，失败返回 `-E_NO_MEM`。得到末级项后，识别旧项属于空映射、同页或异页三种情况，再按照 `perm` 生成有效叶项。写入 PTE 后使地址转换缓存失效，再清理被替换的旧页。操作成功返回 `0`。

`page_remove()` 用 `get_page()` 同时取得旧物理页描述符与 PTE 地址，查不到有效映射时直接返回。存在映射时，先清除页表项，然后通过 `tlb_invalidate()` 执行 `sfence.vma`，最后由 `release_mapping()` 减少旧页引用，减到零时归还该页。中间页表仍由页表所有者管理。

例如，若虚拟页 `0x4000` 与 `0x5000` 都映射到同一个物理页，删除前者只将引用数从 2 降到 1。后者仍需使用数据。另一个容易混淆的情况是同页更新权限，此时页表项可以更新，引用数仍保持原值。

#### 实现迭代过程

##### 第一次迭代

提示词先要求生成插入、替换和删除的实现，再逐条列出三类原映射状态。规格将 PTE 内容、权限和引用计数设为独立可检查的结果。实现复用框架查表函数和页描述符接口，统一用 `release_mapping()` 处理引用归零。

##### 第二次迭代

核对 Sv39 实际访问要求时，处理了两个实现边界。只带有效位的表项会按目录项解释，因此普通数据页补上合法的读或执行权限，可写页补读权限。叶项预设 `A` 和必要的 `D`。如果只成功分配了上层目录、下一层分配失败，则回滚刚建立的目录并归还其物理页。

阶段日志还记录了两个启动症状。使用 `-device loader` 时，OpenSBI 的 `Next Address` 为 0。改用 `-kernel` 后，CPU 进入内核，但写入 `satp` 后在 `0x80200038` 发生取指缺页。为此在 `entry.S` 保留临时低地址恒等映射，跳到高地址后再撤销。后续对 `0x100` 的写缺页则通过修正 Sv39 的目录项和叶项编码解决。阶段日志中 `[Test PMM] PASS` 与 `[PMM allocation rollback] PASS` 均通过。见 [页表阶段日志](./logs/lab4-02-pmm.txt)。

---

### 功能模块：内核线程创建与初始化

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现/修改的函数：**

```c
static struct proc_struct *alloc_proc(void);
void proc_init(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
static void copy_thread(struct proc_struct *proc, uintptr_t stack,
                        struct trapframe *tf);
```

| 函数 | 本实验中的作用 |
|------|----------------|
| `alloc_proc()` | 申请并清零 PCB，设置 `PROC_UNINIT`、`pid=-1`、默认启动页表以及链表节点。失败返回 `NULL` |
| `proc_init()` | 初始化链表及 PID 哈希表，给正在运行的代码登记 PID 0 的 `idleproc`。使用原来的 `bootstack`，设置 `current` 和调度请求，再创建 PID 1 的 `initproc` |
| `kernel_thread()` | 根据指定函数和参数构造临时 Trap frame。用 `s0/s1` 保存函数地址和参数，`epc` 指向 `kernel_thread_entry`。通过设置 `SPP/SPIE` 与清除帧内 `SIE`，让以后 `sret` 进入 S 模式并恢复中断使能 |
| `do_fork()` | 检查线程数量上限，分配 PCB 和两页内核栈，记录父线程，配置内存与运行现场，分配 PID、登记链表及哈希表。资源齐备后才唤醒子线程，成功返回 PID，失败返回负错误码并清理已分配资源 |
| `copy_mm()` | 本实验的两个内核线程共用启动页表，子线程的 `mm` 设为 `NULL`，直接返回 `0` |
| `copy_thread()` | 把临时 Trap frame 复制到子线程内核栈顶下方。帧中的 `sp` 用于最终恢复，PCB 的 `context.sp` 则指向帧起点，`context.ra` 指向 `forkret` |

#### 实现迭代过程

##### 第一次迭代

提示词用“登记已在运行的线程”和“准备尚未运行的线程”拆开两个创建路径。规格明确先取得资源和运行现场，再分配 PID、挂到链表并置为可运行。这样调度器以后见到 `PROC_RUNNABLE` 的线程时，PCB 和栈已经可用。阶段测试在 `proc_init()` 完成后检查 `current`、PID、父子关系、内核栈及初始上下文，得到 `[Test Process Create] PASS`。见 [线程创建阶段日志](./logs/lab4-03-process-create.txt)。

这部分核对的关键是两份现场保存的位置。父线程栈上的临时帧会随 `kernel_thread()` 返回而失效，所以 `copy_thread()` 必须将内容复制到子线程自己的栈，而不能只保存临时变量的指针。PCB 里的 `context` 负责把 CPU 送到 `forkret`，栈上的 Trap frame 再负责把 CPU 送到线程入口。

---

### 功能模块：调度与上下文切换

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现/修改的函数：**

```c
void cpu_idle(void);
void schedule(void);
void proc_run(struct proc_struct *proc);
void switch_to(struct context *from, struct context *to);
```

| 函数 | 本实验中的作用 |
|------|----------------|
| `cpu_idle()` | 循环检查当前线程的 `need_resched`。启动时字段为 1，主动进入第一次调度 |
| `schedule()` | 保存本地中断状态、清调度请求。从 `idleproc` 出发时从表头扫描，从普通线程出发时从该线程的下一项开始循环扫描。跳过不可运行项，找不到合适的候选者就用 `idleproc`。将被选线程的 `runs` 加一，再调用 `proc_run()` |
| `proc_run()` | 按需切换线程。先保存旧 PCB，更新 `current`，写入目标 Sv39 根页表并刷新 TLB，最后把两个 `context` 的地址交给汇编。准备过程在本地中断保护下执行 |
| `switch_to()` | `a0` 指向旧 `context`，`a1` 指向新 `context`。依次保存、加载 `ra`、`sp` 和 `s0`～`s11`，最后用新 `ra` 执行 `ret` |

第一次切换的 `ret` 跳到 `forkret`，它调用 `forkrets(current->tf)`。汇编将帧地址移到 `sp`，转入 `__trapret`。恢复代码把 `tf->epc` 写入 `sepc`，再由 `sret` 进入 `kernel_thread_entry`。入口把 `s1` 中的字符串地址放进 `a0`，用 `jalr s0` 调用 `init_main()`，因此能打印创建时传入的参数。

#### 实现迭代过程

##### 第一次迭代

提示词将“遍历候选者”“更新当前线程和页表”“保存与恢复寄存器”分为三个步骤，并将 `struct context` 的布局作为汇编实现的约束。完整构建时统一了两个接口类型。SLOB 归还页时把地址转换成 `kva2page()` 所需的指针类型。评分用线程入口的返回类型对齐 `kernel_thread()` 的函数指针签名，保留测试逻辑。普通 QEMU 在 64 MiB 和 128 MiB 配置下均打印三行 `initproc` 消息。

##### 第二次迭代

本机运行原评分脚本时，内核已经编译和链接，三个分项仍显示 `no $qemu_out`，总分是 `0/30`。复现发现旧脚本以 `-S` 暂停 QEMU，等待 GDB 连接后继续。环境里没有可用的 GDB 时，虚拟机停在启动前，串口文件没有测试输出，因此三个检查一同失败。见 [原问题复现日志](./logs/lab4-grade-before-fix.txt)。

修复提交 `2826901` 让评分脚本直接运行注入测试的 QEMU 内核，等待内核经 SBI 退出，保留超时、退出状态和标准错误。用 QEMU 4.1.1 和 10.0.13 重新验证，均得到 **30/30**。普通启动仍按框架在 `init_main()` 返回后进入退出处理。这次迭代将“内核功能”和“评分启动及收集输出”作为两个独立的排查步骤。

各模块的接口依赖、保证条件和验收要求整理在 [Lab4 提示词汇总](./lab4-prompt.md)。编写规格时先列框架可依赖的接口，再给出成功、失败和边界行为，最后用断言或串口输出定义可观察的验收结果。

---

## 五、测试与验证

### 5.1 本机命令与结果

从 Lab4 仓库根目录构建、启动和评分。普通启动打印三行线程信息后，框架的 `do_exit()` 进入 `panic` 和调试监控器，当前版本的监控器会调用 `sbi_shutdown()`。

```bash
make -C code
make -C code grade
make -C code qemu
```

下面是已有实验记录。课程三项每项 10 分，以脚本判定和串口结果为准。

| 项目 | 结果与依据 |
|------|------------|
| 迁移阶段编译 | 初始化、页分配和 Trap 相关源文件编译完成。[迁移日志](./logs/lab4-01-migration.txt) |
| 完整构建 | 完成内核链接并生成 `bin/ucore.img`。[构建日志](./logs/lab4-04-build.txt) |
| PMM | 10/10。验证插入、替换、同页更新、删除及引用归零。分配失败回滚由阶段测试另行验证 |
| Process Create | 10/10。验证 PID、父子关系、状态和初始切换现场 |
| Schedule | 10/10。两个评分测试线程均获得 CPU，脚本还检查 `initproc` 的三行输出 |
| 课程总分 | 30/30。[原归档评分](./logs/lab4-04-grade.txt) · [QEMU 4.1.1 复测](./logs/lab4-grade-qemu41.txt) · [QEMU 10.0.13 复测](./logs/lab4-grade-qemu10.txt) |

---

## 六、实验总结与收获

### 对操作系统的理解

| 实验知识点 | 对应的 OS 原理 | 在本实验中的联系与边界 |
|------------|-----------------|------------------------|
| Sv39、`satp`、PTE | 分页地址转换与访问权限 | 内核写入映射，硬件从根表查找，组合物理页号和页内偏移，并检查读、写与执行权限 |
| VMA 与 PTE | 虚拟区间管理与硬件映射 | VMA 描述一段地址的范围与用途，PTE 描述一页当前如何映射。实验运行 VMA 自检和显式页映射 |
| 引用计数与 TLB | 共享资源生命周期与地址转换缓存 | 多条映射可共用同一物理页。撤销映射时先令旧转换失效，再判断该页能否回收 |
| PCB、内核栈与共享页表 | 执行流与资源管理 | 两条内核线程共用内核地址空间，各有 PCB、内核栈和保存的运行现场 |
| `context` 与 Trap frame | 函数级线程切换与 Trap 返回 | `switch_to()` 保存 14 个关键寄存器。首次启动再用构造好的 Trap frame 恢复线程入口、参数和特权级 |
| `schedule()` 与本地中断保护 | 可运行状态、调度与临界区 | 调度器扫描候选线程。切换期间屏蔽本地中断，保证 `current` 的更新与寄存器切换衔接 |
