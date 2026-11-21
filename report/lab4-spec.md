# Lab4 功能规格

## 0. 迁移 Lab2 / Lab3

- 基线为 `lab3` 的 `705ef48`。保留 Git 历史，Lab4 使用手册配套框架。
- 复用 `page_init()` 与 Best-Fit 的分配、释放和合并逻辑，接到 Lab4 的物理页管理器接口。保留框架测试。
- 复用 Trap 保存和恢复、时钟中断与断点/非法指令处理。Lab4 使用框架的 `forkrets` 和 `sstatus.SUM`。时钟中断继续重新设定定时事件和计数。
- 验收时编译启动、物理页管理和 Trap 对象，最终在完整内核上验证运行。

## 1. 虚拟内存页操作

- `page_insert(pgdir, page, la, perm)` 成功返回 `0`，无法分配中间页表时返回 `-E_NO_MEM`。`la` 可以带页内偏移。页表以 Sv39 的 4 KiB 页为单位。
- 新映射给目标页增加一个引用。替换不同物理页时，撤销旧引用，旧页引用为零时回收。对同一物理页重建映射只更新权限，引用计数保持不变。
- `perm` 中的权限位写入新 PTE。Sv39 叶项至少要有 `R` 或 `X`，可写叶项必须可读。因此缺少读/执行权限的调用默认可读，仅指定写权限的调用得到读写映射。有效 PTE 同时带 `V`。
- `page_remove(pgdir, la)` 查找已有映射，有映射时清除 PTE 并减少物理页引用，无映射时直接返回。已建立的中间页表由页表所有者管理。
- 更新 PTE 后使对应 TLB 条目失效，再回收不再使用的物理页。若只分配到一层中间页表，撤销本次新建的中间目录。
- 中间页表项的 `U/A/D` 保持清零。叶项预设 `A`，可写叶项预设 `D`。启动汇编通过临时恒等映射完成 `satp` 切换，跳到高地址后撤销这段临时映射。QEMU 通过 `-kernel` 把内核入口告知固件。
- 验收覆盖建立映射、不同页替换、同页权限更新、引用归零、重复删除和页表分配失败。

## 2. 内核线程创建和初始化

- `alloc_proc()` 分配并初始化 PCB，默认状态为 `PROC_UNINIT`，PID 为 `-1`，页表根是 `boot_pgdir_pa`。
- `proc_init()` 初始化进程链表和 PID 哈希表。`idleproc` 复用当前现场和 `bootstack`，PID 为 `0`。设定 `current` 后，创建 PID 为 `1` 的 `initproc`，入口为 `init_main`。
- `kernel_thread(fn, arg, flags)` 构造初始 Trap frame。`s0` 保存函数入口，`s1` 保存参数，`epc` 指向 `kernel_thread_entry`，`SPP` 和 `SPIE` 置位，`SIE` 清零。
- `do_fork()` 获得 PCB 和两个物理页组成的内核栈，复制线程现场，分配唯一 PID，并在中断保护下登记、唤醒。分配失败时清理已经取得的资源，返回负错误码。
- `copy_thread()` 把 Trap frame 放在新内核栈顶部，子线程 `a0` 为 `0`，`context.ra` 指向 `forkret`。`copy_mm()` 保留接口，当前内核线程共用启动页表，`mm` 为 `NULL`。
- 验收查看 `current`、线程身份、状态、父子关系、栈和初始上下文。

## 3. 调度与切换

- `cpu_idle()` 在 `need_resched` 置位时调用 `schedule()`。调度器从当前线程后面循环扫描 `proc_list`，从 `idleproc` 出发时从表头扫描。选中可运行线程后累加其 `runs`，没有合适候选时回退到 `idleproc`。
- `proc_run()` 在保存中断状态后更新 `current`，以 Sv39 格式写入 `satp`，刷新 TLB，并调用 `switch_to()`。同一线程继续运行时无需切换。
- `switch_to(from, to)` 按 `struct context` 保存与恢复 `ra`、`sp`、`s0`–`s11`。新线程首次经过 `forkret`、`forkrets`、`__trapret`、`kernel_thread_entry`，进入指定函数。
- 普通 QEMU 启动应输出 `initproc` 的三行消息。`init_main()` 返回时保留框架 `do_exit()` 的 `panic` 行为。`make grade` 的 PMM、Process Create、Schedule 三项各 10 分。
