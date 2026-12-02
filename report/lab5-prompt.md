# Lab5 提示词汇总

**实验成员** 2411127-王淦

基于 Lab5 指导书、实际交互、实现代码和验收日志整理，沿用 Lab3、Lab4 的 `[PROMPT]`、`[RELY]`、`[GUARANTEE]`、`[SPECIFICATION]` 格式。各模块提示词由 Codex 根据任务和实现复盘整理。实验期间的用户原话见文末。

## 0. 导入框架与迁移 Lab2–Lab4

### [PROMPT]

在课程 Lab5 框架中接入已完成的 Lab2–Lab4 功能。先定位旧实验标记和对应的 Lab5 接口，再移植物理页管理、Trap 保存恢复以及进程调度代码。按 Lab5 引入的用户栈和进程树要求调整已有实现。

### [RELY]

- Lab2 的 `page_init()` 和 First-Fit 分配器。Lab5 已有 `default_check()`，继续使用框架的自检入口。
- Lab3 的 `__alltraps`、`RESTORE_ALL` 和时钟处理。Lab5 的 `SAVE_ALL` 已按 `sscratch` 区分来自 U 态和 S 态的 Trap。
- Lab4 的 `page_insert()`、`page_remove()`、`schedule()`、`switch_to()`、`proc_run()` 和首次切换逻辑。

### [GUARANTEE]

内核启动后通过物理内存和页表自检。内核线程可以正常切换，Trap 返回路径能分别恢复 U 态或 S 态的执行现场。

### [SPECIFICATION]

1. 复用 Lab2 的 First-Fit 实现和物理页初始化。保留 Lab5 自检，并用设备树和内核映射上限确定可管理范围。
2. 按 Sv39 规则设置非叶项和叶项。更新叶项时同步更新物理页引用计数与 TLB。页表创建失败时回收本次新建的目录。
3. `__alltraps` 将陷阱帧地址放入 `a0` 后调用 `trap()`。`RESTORE_ALL` 从帧恢复 `sstatus`、`sepc` 和通用寄存器，最后恢复 `sp`。根据 `SPP` 为返回 U 态设置 `sscratch` 中的内核栈顶，为返回 S 态将其清零。
4. 时钟中断重新设置计时事件并标记 `need_resched`。保留框架的 `wakeup_proc()`，移植 Lab4 的调度与上下文切换逻辑。保留实验标记，将已完成位置的 `YOUR CODE` 标为 `2411127`。

## 1. 用户态系统调用

### [PROMPT]

在 `code/kern/trap/trap.c` 和 `code/kern/syscall/syscall.c` 打通用户态 `ecall` 的入口、分发和返回路径。对照 `code/user/libs/syscall.c` 与 `code/libs/unistd.h` 确认寄存器约定和调用号，处理非法编号和非法用户指针。用课程自检核对实际返回值。

### [RELY]

- `trap()` 将本次陷阱帧暂存到 `current->tf`。内核读取保存的 `a0` 作为调用号，将 `a1` 至 `a5` 解释为参数，最后写回保存的 `a0`。
- `libs/unistd.h` 提供 `SYS_*` 编号。进程管理由 `do_*` 函数完成，控制台字符输出和页表遍历使用已有接口。
- `user_mem_check()`、`copy_from_user()`、`copy_to_user()` 负责用户内存检查和数据复制。

### [GUARANTEE]

合法调用使用正确的参数和接口，返回值能被用户程序读取。未定义或超出分发表范围的调用返回 `-E_INVAL`。处理完毕后从 `ecall` 的下一条指令继续执行。

### [SPECIFICATION]

1. 识别 `CAUSE_USER_ECALL`，将 `tf->epc` 增加四字节后调用 `syscall()`。在查分发表前检查编号上下界和空入口。
2. 接入 `exit`、`fork`、`wait`、`exec`、`yield`、`kill`、`getpid`、`putc`、`pgdir` 九个处理函数。用户库使用显式寄存器传参，并按返回值类型读取 `a0`。
3. 在访问用户参数的内核路径中核对地址范围、VMA 权限和 PTE 权限。用 `badarg` 检查不可写的退出码存储地址。
4. 用注入测试核对 `getpid`、非法编号和 `epc` 的变化，用 `hello` 验证用户态打印及 PID 输出。

## 2. 创建并装载第一个用户进程

### [PROMPT]

在 `code/kern/process/proc.c` 中接通 `init_main()`、`user_main()`、`kernel_execve()`、`do_execve()` 和 `load_icode()`。复用 PCB、内核线程与陷阱帧恢复接口。实现 ELF 装载、用户栈初始化和第一次返回 U 态，并说明可以从哪些寄存器确认切换正确。

### [RELY]

- 框架在构建时嵌入用户 ELF，并通过 `KERNEL_EXECVE`、`KERNEL_EXECVE2` 获得其位置。普通启动执行 `exit`，评分构建由 `TEST` 选择用户程序。
- `setup_pgdir()` 建立根页表并继承内核映射。`mm_map()`、`pgdir_alloc_page()` 和 `page2kva()` 用于建立 VMA、创建页映射和填充物理页。
- `forkrets()` 能切到指定陷阱帧并跳入 `__trapret`。`sret` 根据 `sepc` 和 `sstatus.SPP` 恢复执行。

### [GUARANTEE]

有效的 RISC-V ELF 从其入口在 U 态执行，用户段权限、BSS 和栈布局正确。装载失败会释放新分配的地址空间。已有程序映像在新映像装载成功后才释放。

### [SPECIFICATION]

1. `init_main()` 创建执行 `user_main()` 的内核线程，之后等待并回收子进程。`user_main()` 按构建模式选定用户 ELF。
2. 校验 ELF 头、程序头范围、段的 `p_filesz` 和 `p_memsz`、用户虚拟地址范围以及入口权限。按 `PT_LOAD` 的权限建立 VMA 和映射，复制文件数据，将 BSS 对应的内存清零。
3. 建立用户栈并保留栈底保护页。装载完毕后，在陷阱帧中写入 `epc` 和用户 `sp`，清除 `SPP` 并设置 `SPIE`。更新 `satp` 后刷新地址转换，再复用 `__trapret` 进入用户态。
4. 用 `hello` 的 `hello pass.` 检查第一次进入 U 态，用 `testbss` 检查清零和越界后的行为，并核对退出后的内存回收自检。

## 3. 复制用户进程

### [PROMPT]

在 `code/kern/process/proc.c` 实现 `do_fork()` 和 `copy_mm()`，并接通 `code/kern/mm/vmm.c` 中的 `dup_mmap()` 与 `code/kern/mm/pmm.c` 中的 `copy_range()`。先列出各阶段需要取得和释放的资源，再实现普通 `fork()` 的独立用户页复制，保留内核线程创建路径和 `CLONE_VM` 共享语义。

### [RELY]

- `alloc_proc()`、`setup_kstack()`、`copy_thread()` 提供 PCB、内核栈和初始运行现场。
- `mm_create()`、`setup_pgdir()`、`vma_create()`、`get_pte()`、`page_insert()` 提供地址空间与页复制的基础操作。
- `get_pid()`、`hash_proc()`、`set_links()`、`wakeup_proc()` 用于登记新进程。`exit_mmap()`、`put_pgdir()`、`mm_destroy()` 用于清理部分建立的地址空间。

### [GUARANTEE]

父进程取得新的子 PID，子进程从相同的用户执行位置继续并取得返回值 `0`。普通 `fork()` 的父子进程分别拥有自己的用户页。失败路径归还已分配的资源。

### [SPECIFICATION]

1. `do_fork()` 检查进程数上限，分配 PCB 和内核栈，记录父进程，再准备地址空间与子进程现场。
2. 由 `copy_mm()` 决定共享或复制地址空间。普通 `fork()` 调用 `dup_mmap()` 复制 VMA，再用 `copy_range()` 分配物理页、复制内容并建立对应映射，保留原页权限。
3. `copy_thread()` 保留子侧用户栈和执行位置，将子侧 `a0` 置零。资源准备完成后，在本地中断保护下分配 PID、登记进程并设为可运行。
4. 用 `forktest` 核对连续创建和回收 32 个子进程，用 `forktree` 检查多层父子关系以及孤儿进程的回收。

## 4. 其余系统调用与进程控制

### [PROMPT]

在 `code/kern/process/proc.c` 补齐 `do_exit()`、`do_wait()`、`do_yield()` 和 `do_kill()`。以父进程通过 `waitpid()` 读取退出码为例，说明谁释放地址空间、谁释放内核栈和 PCB。完成睡眠唤醒、孤儿进程接管，以及 `code/kern/trap/trap.c` 中用户态返回前的调度和终止检查。

### [RELY]

- 进程状态、等待状态和退出标志分别使用 `PROC_SLEEPING`、`PROC_ZOMBIE`、`WT_CHILD`、`WT_INTERRUPTED`、`PF_EXITING` 等已有定义。
- `wakeup_proc()` 使进程可运行并清除等待状态。`schedule()` 根据进程状态选择下一个执行者。
- `mm_count` 记录共享地址空间的引用。`unhash_proc()`、`remove_links()`、`put_kstack()` 和 `kfree()` 用于最终回收。

### [GUARANTEE]

子进程退出后，父进程能读取退出码并回收它一次。父进程退出时，剩余子进程交给 `initproc`。让出 CPU 和终止请求在相应执行点生效。

### [SPECIFICATION]

1. `do_exit()` 切回内核页表、释放当前进程对 `mm` 的引用、存储退出码并进入僵尸态，唤醒等待的父进程，再交出 CPU。
2. `do_wait()` 支持按 PID 或等待任一子进程。子进程仍在运行时进入 `WT_CHILD` 睡眠，醒来后重新查找。将退出码复制成功后解除子进程登记，回收其栈与 PCB。
3. `do_yield()` 设置 `need_resched`。`do_kill()` 设置 `PF_EXITING`，在目标等待可以中断时唤醒它。用户态返回和等待路径检查该标志并处理退出。
4. 用 `exit`、`badarg`、`yield`、`spin` 和 `waitkill` 覆盖退出码、重复等待、非法参数、主动让出 CPU、终止运行中与等待中的进程。

## 5. 评分兼容性排查

### [PROMPT]

分析 `make grade` 中的编译、内核启动和串口输出。遇到 `no $qemu_out` 时，先定位 QEMU 的启动和日志收集流程，明确 GDB 是否参与放行，再调整评分运行方式并执行完整复测。

### [RELY]

- `code/tools/inject.py` 在临时目录注入测试。`code/tools/grade.sh` 按用例构建镜像、运行 QEMU 并检查串口日志。
- 兼容处理可以使用 `DEBUG_GRADE` 区分评分构建。内核已有 `sbi_shutdown()`，可在完成资源回收自检后结束该次评分运行。

### [GUARANTEE]

每个评分用例正常启动、输出结果并在有界时间内结束。启动失败时显示实际错误。原有用例、预期输出和计分条件继续生效。

### [SPECIFICATION]

1. 让评分脚本直接运行 QEMU，在测试内核输出 `init check memory pass.` 后通过 SBI 关机。为 QEMU 设置运行超时并保留标准错误。
2. 核对 `divzero` 的 RISC-V 指令行为，以及 `forktest` 结束时堆页归还对空闲页统计的影响。
3. 执行 `make -C code grade`，确认 13 个用例全部通过，输出 `Total Score: 130/130`。
