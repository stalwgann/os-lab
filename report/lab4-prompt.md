# Lab4 提示词汇总

**实验成员** 2411127-王淦

基于 Lab4 指导书、开工时的模块提示词与功能规格，按 Lab3 的格式整理为可逐模块使用的版本。

## 0. 导入框架与迁移 Lab2 Lab3

### [PROMPT]

基于 Lab3 保存点 `705ef48` 导入课程 Lab4 框架。对照框架中的物理页管理与 Trap 接口，迁移 Lab2 的物理页初始化和 Best-Fit，以及 Lab3 的 Trap 入口、现场恢复和中断异常处理。先说明需要迁移的函数及其依赖，再给出修改与分阶段验证步骤。

### [RELY]

- Lab2 已实现 `page_init()` 和 Best-Fit。Lab4 通过 `default_pmm_manager` 使用物理页分配器，内存范围由设备树和本实验的映射上限共同约束。
- Lab3 的 `SAVE_ALL`、`RESTORE_ALL` 与 `struct trapframe` 使用一致的 RV64 布局。Lab4 的 `forkrets` 复用 `__trapret`。
- 现有 Lab4 启动路径负责获取设备树、设置 Trap 入口和创建内核线程。课程评分在临时构建中注入测试。

### [GUARANTEE]

物理页分配与 Trap 返回能在 Lab4 的接口及启动顺序下工作。Lab4 可沿同一条 Trap 返回路径恢复新线程的初始现场。

### [SPECIFICATION]

1. 在 Lab4 框架中迁移 `page_init()` 和 Best-Fit 的分配、释放及合并逻辑，按照 `KERNTOP - PHYSICAL_MEMORY_OFFSET` 限制可管理物理地址，保留空闲页自检。
2. 按 Trap frame 槽位恢复 `sstatus`、`sepc` 与通用寄存器，最后恢复 `sp`。`__alltraps` 将帧地址放入 `a0`，再调用 `trap()`。
3. 保留 Lab4 的 `forkrets` 和 `idt_init()` 中的 `SUM` 设置。时钟分支继续设置下一次事件、累计 `ticks` 与周期输出，去除 Lab3 按输出次数自动关机的逻辑。
4. 保留实验标记，按要求将已完成标记中的 `YOUR CODE` 替换为 `2411127`。先编译迁移涉及的源文件，再用完整启动日志核对内存自检与 Trap 路径。

## 1. 虚拟内存页操作

### [PROMPT]

补全 `code/kern/mm/pmm.c` 中的 `page_insert()` 和 `page_remove()`。使用现有 Sv39 页表布局，解释页表项、物理页引用计数和 TLB 的更新顺序。针对新建映射、同页改权限、换到另一物理页和重复删除分别给出验收方法。

### [RELY]

- `get_pte(pgdir, la, create)` 定位 4 KiB 映射的末级项，允许创建缺失的下级页表时传 `create = 1`。`get_page()` 能返回有效映射对应的物理页描述符。
- 框架提供 `pte_create()`、`page2ppn()`、`pte2page()`、引用计数助手、`free_page()` 和 `tlb_invalidate()`。
- `PTE_V` 标记有效项。有效 Sv39 叶项至少要有读或执行权限，可写叶项必须可读。中间目录项只用于引导硬件继续查下一级表。
- `check_pgdir()`、`check_boot_pgdir()` 与课程 PMM 用例可验证表项内容、引用计数和实际读写。

### [GUARANTEE]

建立或更新映射成功时返回 `0`，页表分配失败时返回 `-E_NO_MEM`。同一物理页更新权限时引用数保持不变。无效映射可以重复删除。旧映射失效后才释放失去最后一个引用的物理页。

### [SPECIFICATION]

1. 用 `get_pte(..., 1)` 获得可编辑的表项。分配失败时保留已有映射。若一次查找刚建了上层目录而下层分配失败，撤销新目录并归还其物理页。
2. 新映射给目标页增加一次引用。若旧映射指向同一物理页，只更新权限。若指向不同物理页，先写入新映射并使旧 TLB 结果失效，再减少旧页引用。
3. 给叶项补齐合法的 `R/W/X` 与 `V`。预设 `A`，为可写页预设 `D`。新建的中间目录项保持 `U/A/D` 为零。
4. 删除时用 `get_page()` 查询旧页和表项。清空已有 PTE 后调用 `tlb_invalidate()`，再减少旧页引用。中间页表由页表所有者管理。
5. 验证插入、同页更新、异页替换、引用归零、重复删除及页表分配失败回滚。另核对 Sv39 启动过程和两个虚拟地址映射到同一物理页后的实际读写。

## 2. 内核线程创建与初始化

### [PROMPT]

在 `code/kern/process/proc.c` 中实现 `alloc_proc()`、`proc_init()`、`kernel_thread()`、`do_fork()`、`copy_mm()` 和 `copy_thread()`。说明 `idleproc` 如何沿用启动执行流，`initproc` 如何获得 PCB、内核栈和初始现场。按实际接口解释每个函数的输入、输出和失败清理路径。

### [RELY]

- 框架提供 `struct proc_struct`、`struct context`、`struct trapframe` 和 `KSTACKSIZE`，以及 PID、哈希表和内核栈助手。
- Lab4 两条内核线程共用启动页表，`mm` 为 `NULL`。`idleproc` 使用已有的 `bootstack`。
- `forkret()` 把当前线程的 Trap frame 交给 `forkrets`。汇编入口 `kernel_thread_entry` 把 `s1` 放入 `a0`，再调用 `s0` 指向的函数。

### [GUARANTEE]

初始化后，PID 0 的 `idleproc` 正占用 CPU，PID 1 的 `initproc` 已拥有独立内核栈、初始上下文和可运行状态。失败时返回对应错误码并回收已取得的资源。

### [SPECIFICATION]

1. `alloc_proc()` 申请并清零 PCB，设为 `PROC_UNINIT`，将 PID 设为 `-1`，保存 `boot_pgdir_pa`，初始化链表节点。分配失败返回 `NULL`。
2. `proc_init()` 初始化进程链表和哈希表。给现有执行流登记 `idleproc`，设置 PID、启动栈、初始状态与调度请求，再令 `current = idleproc`。用 `kernel_thread(init_main, "Hello world!!", 0)` 创建 `initproc`。
3. `kernel_thread(fn, arg, flags)` 构造临时 Trap frame。用 `s0` 保存函数地址、`s1` 保存参数，将 `epc` 设为 `kernel_thread_entry`。设置 `SPP` 与 `SPIE`，清除帧内 `SIE`，再调用 `do_fork(flags | CLONE_VM, 0, &tf)`。
4. `do_fork()` 检查线程数上限，创建 PCB，记录父线程，分配内核栈，调用 `copy_mm()` 和 `copy_thread()`。本实验的 `copy_mm()` 令子线程 `mm = NULL`，保留初始化好的启动页表地址。
5. `copy_thread()` 将 Trap frame 复制到新内核栈顶部以下。设置子侧 `a0 = 0` 和恢复后的 `sp`，让 `context.ra` 指向 `forkret`，让 `context.sp` 指向帧起点。
6. 资源齐备后在本地中断保护下分配 PID、登记哈希表和链表、累加线程数并调用 `wakeup_proc()`。返回子线程 PID。验证身份、父子关系、状态、独立栈、共用页表和初始寄存器。

## 3. 调度与上下文切换

### [PROMPT]

完成 `cpu_idle()`、`schedule()`、`proc_run()` 和 `switch_to()`。以第一次从 `idleproc` 切到 `initproc` 为例，说明什么时候选中线程、什么时候换寄存器，以及 `ret`、`sret` 怎样把执行流交给 `init_main()`。提交能够编译的实现和 QEMU、课程评分两类验证结果。

### [RELY]

- `current` 指向当前 PCB。`need_resched` 表示有调度请求。`proc_list` 是双向循环链表，`PROC_RUNNABLE` 表示候选线程可运行。
- `local_intr_save()` 和 `local_intr_restore()` 用于保存并恢复本地中断状态。`pgdir` 是根页表的物理地址。
- `struct context` 按 `ra`、`sp`、`s0`～`s11` 排列。RISC-V 将 `switch_to(from, to)` 的两个参数分别放在 `a0` 和 `a1`。

### [GUARANTEE]

空闲线程能够发起调度，可运行的线程被选中后可以获得 CPU。切换保存旧线程的返回位置、栈和保留寄存器，并按新线程的上下文继续。第一次运行能按预置入口打印指定字符串。

### [SPECIFICATION]

1. `cpu_idle()` 循环检查 `current->need_resched`，置位时调用 `schedule()`。
2. `schedule()` 清除当前线程的调度请求，循环扫描链表。当前是 `idleproc` 时从表头开始，从普通线程出发时从它的下一项开始。只选择可运行候选者，整圈找不到时使用 `idleproc`。增加 `next->runs`，再调用 `proc_run(next)`。
3. `proc_run()` 在目标与当前线程相同时直接返回。需要切换时，保存并关闭本地中断，保留旧 PCB，更新 `current`，将目标根页表的页号与 Sv39 模式组合写入 `satp`，刷新 TLB，最后调用 `switch_to()`。
4. `switch_to()` 按结构体偏移成组保存和加载 14 个寄存器，最后执行 `ret`。核对新线程依次经过 `forkret`、`forkrets`、`__trapret` 和 `kernel_thread_entry`，然后进入 `init_main()`。
5. 普通 QEMU 启动查看 `initproc` 的 PID、名称和三行输出，并记录它返回后框架 `do_exit()` 的行为。课程评分核对 PMM、Process Create、Schedule 三项结果。如果只有编译输出和 `no $qemu_out`，先定位虚拟机启动、调试器和串口记录，再根据日志判断内核实现。
