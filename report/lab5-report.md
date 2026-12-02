# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 5 用户程序（RISC-V uCore 用户态与进程管理） |
| **小组成员** | 2411127-王淦 |
| **完成日期** | 2026-12-02 |

---

## 一、实验目的

1. 理解内核如何为第一个用户进程建立地址空间，装载 ELF，并通过 `sret` 进入 U 态。
2. 跟踪一次系统调用，说明调用号、参数和返回值怎样经由寄存器与陷阱帧在用户态和内核态之间传递。
3. 实现用户进程创建、退出、等待、主动让出 CPU 和请求终止，验证进程状态转换与内存回收。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|----------|------|
| 2411127-王淦 | ChatGPT Work 中的 Codex | GPT-6 系列 | 整理任务、生成与修改实现、诊断评分故障、整理文档 |

| 项目 | 环境 |
|------|------|
| 操作系统与编辑器 | Windows、WSL Ubuntu 22.04、VS Code |
| 目标架构与工具链 | RV64、`riscv64-unknown-elf-gcc`、GNU Binutils、GNU Make |
| 构建与仿真 | 本机使用 `qemu-system-riscv64` 和 OpenSBI。AI 侧复测使用 QEMU 10.0.13 |
| 版本管理 | `/mnt/d/OS/os-lab` 仓库，在 `lab4` 基础上创建 `lab5` 分支 |

本次由王淦确认实验范围并提供框架、在 WSL 导入和应用补丁、执行课程评分及提交代码。Codex 根据指导书和前置实验源码辅助迁移、编写 Lab5 实现、修复评分兼容问题，并运行独立复测。提示词文件按实际交互及源码整理，文件末尾单列了对话摘录。

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab4 建好了线程创建和切换的基础。Lab5 沿用 `idleproc`、`initproc`、`switch_to()` 和 Trap 返回路径，新增用户地址空间与系统调用。实验先迁移 Lab2 的 First-Fit 和物理页初始化、Lab3 的 Trap 处理、Lab4 的 Sv39 映射与调度，再把内核线程启动、用户程序装载以及用户进程回收接起来。移植时选用 Lab2 的 First-Fit 实现，与课程框架的分配器自检配套。

1. `proc_init()` 登记 `idleproc`，并创建运行 `init_main()` 的内核线程。`init_main()` 创建运行 `user_main()` 的过渡线程，随后等待子进程。
2. 过渡线程第一次切入时，`switch_to()` 恢复初始 `context`，经 `forkret()` 和 `sret` 到达 `kernel_thread_entry`，再调用 `user_main()`。此时执行权限仍为 S 态。
3. `user_main()` 选择镜像内的 ELF。`kernel_execve()` 调用装载逻辑，再与 `forkrets()`、`__trapret` 衔接。这次 `sret` 根据新陷阱帧进入 U 态。
4. 用户程序借助 `ecall` 请求输出或控制进程。内核处理完成后，恢复陷阱帧并返回用户态。进程结束时，内核先处理其地址空间，再由父进程读取退出码并完成回收。

`context` 和 `trapframe` 在这条路径中各有用途。`context` 记录调度切换需要的 `ra`、`sp` 和保存寄存器，由 `switch_to()` 使用。`trapframe` 记录 Trap 返回所需的完整通用寄存器及 `sstatus`、`sepc` 等状态，由 `RESTORE_ALL` 使用。Lab5 的 `SAVE_ALL` 会依据 `sscratch` 在用户 Trap 入口切到内核栈。返回 U 态前，`RESTORE_ALL` 把当前内核栈顶写入 `sscratch`，再恢复用户 `sp`。返回 S 态时，`sscratch` 清零。

```text
proc_init → idleproc / initproc → init_main → kernel_thread(user_main)
调度子进程 → kernel_thread_entry → user_main → kernel_execve → do_execve → load_icode
forkrets → __trapret → RESTORE_ALL → sret → 用户 ELF 入口
用户 ecall → __alltraps → SAVE_ALL → trap → exception_handler → syscall
用户 exit → 内核 do_exit → 父进程 do_wait → 回收内核栈与 PCB
```

### 3.2 功能的逐步实现

1. **迁移 Lab2–Lab4。** 将物理页初始化、First-Fit、Trap 保存恢复、Sv39 页表操作以及调度逻辑移入 Lab5。入口页表先用恒等映射跨过启用分页的阶段，进入高虚拟地址后撤掉临时映射。依据 `SPP` 区分两种 Trap 返回方式，并为用户进程保留内核栈顶。
2. **跑通用户程序入口。** 为过渡线程装载 ELF，建立用户栈和初始 Trap frame。结合 `hello` 核对首次进入 U 态、控制台输出、`getpid()` 及返回路径。
3. **补齐复制和进程控制。** 实现 `fork()` 的用户空间复制，以及 `exit()`、`wait()`、`yield()`、`kill()` 对应的内核处理，使 `initproc` 能完成资源回收自检。
4. **提交并验收。** 在原仓库应用前置迁移后的实现补丁。遇到评分无串口输出时应用评分兼容补丁。本机复测 13 项全部通过后提交代码。

---

## 四、实验内容与实现

### 功能模块：用户态系统调用

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现或修改的函数**

```c
void exception_handler(struct trapframe *tf);
void syscall(void);
```

另实现 `sys_exit()`、`sys_fork()`、`sys_wait()`、`sys_exec()`、`sys_yield()`、`sys_kill()`、`sys_getpid()`、`sys_putc()` 与 `sys_pgdir()`。

| 位置 | 实现与作用 |
|------|------|
| `user/libs/syscall.c` | 用户库把调用号放入 `a0`，把本文件使用的参数放进 `a1`、`a2`，执行 `ecall`，从 `a0` 读取返回值。 |
| `kern/trap/trap.c` | `trap()` 把本次陷阱帧暂存到 `current->tf`。`exception_handler()` 识别用户态的 `CAUSE_USER_ECALL`，推进 `tf->epc` 四字节，再调用 `syscall()`，使返回后从 `ecall` 的下一条指令继续。其他来自 U 态的异常按进程退出处理。 |
| `kern/syscall/syscall.c` | `syscall()` 从陷阱帧读取 `a0` 和 `a1` 至 `a5`，检查调用号和分发表中的对应入口，将结果写回陷阱帧的 `a0`。九个 `sys_*` 处理函数分别接入 `exit`、`fork`、`wait`、`exec`、`yield`、`kill`、`getpid`、`putc` 和 `pgdir`。 |
| `kern/mm/vmm.c` | `user_mem_check()` 核对地址范围、VMA 权限和实际页表项。`copy_from_user()` 与 `copy_to_user()` 在检查通过后复制数据。 |

#### 实现迭代过程

##### 第一次迭代

**规格与提示词设计**。模块规格要求合法的调用按 Lab5 ABI 分发，非法编号返回 `-E_INVAL`，用户指针经检查后才被访问。把规格改写成提示词时，先给出陷阱帧字段、系统调用表和已有 `do_*` 接口，再把 `getpid` 的返回值、非法编号以及 `epc` 从 `0x1000` 推进到 `0x1004` 作为验证条件。

AI 根据用户库和 `libs/unistd.h` 核对 Lab5 的调用约定并实现分发表。课程在临时构建中注入测试，用 `getpid` 检查从陷阱帧读取调用号和写回 `a0` 的路径，另检查编号 0 返回 `-E_INVAL`。`hello` 走实际的用户态调用路径，`badarg` 检查 `waitpid` 传入的无效指针。

原框架的用户库按固定数量读取 C 可变参数，并把 `a0` 以 8 字节写回 `int` 返回变量。整理实现时改用显式寄存器约束，使参数准备和返回值读取与类型一致。

---

### 功能模块：创建并装载第一个用户进程

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现或修改的函数**

```c
static int init_main(void *arg);
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
```

| 函数 | 实现与作用 |
|------|------|
| `alloc_proc()`、`kernel_thread()` | 分配并初始化 PCB。构造初始陷阱帧，将目标函数和参数分别放入 `s0`、`s1`，令初次运行进入 `kernel_thread_entry`。 |
| `init_main()`、`user_main()` | 创建过渡线程并通过 `do_wait()` 回收用户进程。过渡线程使用框架给出的符号确定 ELF 数据的位置。普通启动默认执行 `exit`，评分时根据 `TEST` 选择用例。 |
| `load_icode()` | 检查 ELF 和程序头边界。按可装载段建立 VMA 和用户页表映射，拷贝 ELF 数据并清零 BSS。建立用户栈，保留栈底保护页。装载成功后切换根页表，把 ELF 入口写到 `tf->epc`、用户栈顶写到 `tf->gpr.sp`，并让 `sstatus.SPP` 为 0。 |
| `do_execve()`、`kernel_execve()` | `do_execve()` 校验输入，成功装载后更新进程名、释放对旧地址空间的引用。`kernel_execve()` 经过 `forkrets()` 跳到 `__trapret`。`RESTORE_ALL` 恢复用户现场，`sret` 从 ELF 入口开始执行。 |

#### 实现迭代过程

##### 第一次迭代

**规格与提示词设计**。模块规格把第一个用户程序的启动拆成程序映像有效、页表有效和返回现场有效三个条件。装载失败时回收本次分配的地址空间，旧映像在新映像装载成功后才释放。写提示词时明确提供 `setup_pgdir()`、`mm_map()`、`pgdir_alloc_page()` 和 `forkrets()` 的接口，并指定 `hello`、`testbss` 的验收输出。

AI 辅助实现 ELF 检查、用户页装载和第一次 `sret` 路径。`load_icode()` 根据 ELF 的 `PT_LOAD` 段确定映射和权限。段的 `p_memsz` 可以大于 `p_filesz`，新增区域零填充。设置用户栈后，`forkrets()` 复用已有 Trap 返回入口。AI 侧首次运行 `hello` 打印了 `hello pass.`，并通过退出后的内存检查。

##### 第二次迭代

完整交叉编译时，新版 GCC 对 `kva2page()` 的整数参数报类型错误，汇编阶段也提示 `fence.i` 需要 `Zifencei` 扩展。AI 将内核地址显式转换为指针，并在构建中指定 `-march=rv64gc -mabi=lp64`，随后完整生成内核镜像。

同一轮复测的 `divzero` 用例缺少 `value is -1.`。C 整数除零是未定义行为，优化后可能不生成除法指令。用例改为直接执行 RISC-V `divw`，保留原来的预期输出并重新通过评分。

---

### 功能模块：复制用户进程

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现或修改的函数**

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
```

| 函数 | 实现与作用 |
|------|------|
| `do_fork()` | 创建 PCB 和内核栈，准备地址空间与运行现场。资源准备成功后再分配 PID、登记哈希表和父子关系，并通过 `wakeup_proc()` 让子进程可运行。 |
| `copy_mm()` | 内核线程可沿用内核页表。使用 `CLONE_VM` 时共享并增加 `mm` 的引用计数，普通 `fork()` 分配独立的 `mm` 和根页表。 |
| `dup_mmap()`、`copy_range()` | `dup_mmap()` 复制父进程的 VMA。`copy_range()` 遍历已有映射，给子进程分配物理页、复制内容并保留权限。部分分配失败时撤销已建立的资源。 |
| `copy_thread()` | 保存子进程的初始陷阱帧与 `context`。子进程陷阱帧的 `a0` 置为 0，父进程则由系统调用返回值获得子进程 PID。 |

#### 实现迭代过程

##### 第一次迭代

**规格与提示词设计**。模块规格要求普通 `fork()` 的父子地址空间独立，子进程继承原来的执行位置和用户栈，父子返回值符合接口约定。提示词按 PCB、页表、陷阱帧、进程树的依赖顺序列出步骤，并要求分配失败时按相反顺序回收。

AI 在 Lab4 的 `copy_thread()` 和 `switch_to()` 基础上实现复制流程，并按 Lab5 的 `set_links()` 建立父子关系。实现先完成地址空间与陷阱帧，再登记 PID 和可运行状态。`forktest` 验证顺利创建并回收 32 个子进程，`forktree` 额外验证多层子进程和孤儿接管路径。

---

### 功能模块：其余系统调用与进程控制

**负责人：** 2411127-王淦

#### 模块功能描述

**需要实现或修改的函数**

```c
int do_exit(int error_code);
int do_wait(int pid, int *code_store);
int do_yield(void);
int do_kill(int pid);
```

| 函数 | 实现与作用 |
|------|------|
| `do_exit()` | 切回内核页表并释放当前进程对旧 `mm` 的引用。记录退出码、进入 `PROC_ZOMBIE`、通知等待的父进程，将子进程交给 `initproc`，再调度其他进程。 |
| `do_wait()` | 查找指定或任一子进程。子进程尚未退出时，父进程以 `WT_CHILD` 睡眠。子进程进入僵尸态后，将退出码写给父进程，再解除登记并释放其内核栈和 PCB。 |
| `do_yield()`、`do_kill()` | `do_yield()` 设置 `need_resched`。`do_kill()` 给目标设置 `PF_EXITING`，必要时唤醒处于可中断等待的进程，由目标在安全的控制点进入退出流程。 |
| `trap()`、`schedule()` | 时钟中断和 `yield` 产生重新调度请求。Trap 即将返回用户态时检查调度和退出标志，调度器在登记的进程中寻找可运行者。 |

#### 实现迭代过程

##### 第一次迭代

**规格与提示词设计**。模块规格明确区分退出时释放的地址空间和等待时释放的内核栈、PCB。提示词给出 `PROC_SLEEPING`、`PROC_ZOMBIE`、`WT_CHILD` 和 `PF_EXITING` 的触发条件，并要求验证退出码、重复等待、非法参数及 `kill` 与睡眠的配合。

AI 辅助实现 `exit` 与 `wait` 两阶段回收。子进程先释放地址空间并保留退出状态，父进程收取退出码后再回收其内核栈和 PCB。`yield` 请求重新调度，`kill` 与 `WT_INTERRUPTED` 配合唤醒目标。`exit`、`badarg`、`spin` 和 `waitkill` 验证退出码、非法参数和指定进程终止。

##### 第二次迭代

`forktest` 首轮已打印 `forktest pass.`，随后却未通过空闲页数量检查。AI 定位到 SLOB 堆保留了空闲页，增加 `kmalloc_trim()`，在获取基线和最终比较前归还完全空闲的堆页。重新运行后，`forktest` 通过，初始化进程打印 `init check memory pass.`。

各阶段的接口依赖、保证条件、详细规格和对话摘录见 [Lab5 提示词汇总](./lab5-prompt.md)。

---

## 五、测试与验证

### 5.1 本机命令与结果

在 WSL 中进入 `os-lab` 仓库根目录。应用实现和评分兼容补丁后，执行课程评分。

```bash
make -C code grade
```

本机首次评分已完成编译和链接，但 13 项都显示 `no $qemu_out`。检查脚本发现原流程依赖 GDB 放行暂停中的 QEMU，同时隐藏了启动错误，现有日志无法确定本机启动失败的具体原因。AI 据此修改评分流程，直接运行 QEMU 并保留启动错误，评分内核在回收自检后经 SBI 关机。王淦应用 `lab5-grade-compat.patch` 后在 WSL 重新运行，13 项结果与输出检查均为 `OK`。

| 项目 | 结果与依据 |
|------|------------|
| 构建 | 评分过程中完成内核链接并生成 `bin/ucore.img` |
| 内核自检 | 进程创建、系统调用、进程控制及物理页、页表和 VMA 自检均通过 |
| 加载、访问与异常用例 | `hello`、`testbss`、`pgdir`、`faultread`、`faultreadkernel`、`badsegment`、`divzero`、`softint` 通过 |
| 进程控制用例 | `yield`、`badarg`、`exit`、`spin`、`forktest` 通过 |
| 本机课程总分 | `Total Score: 130/130` |
| AI 侧复测 | QEMU 10.0.13 完整评分 130/130。64 MiB 下另跑 `hello`、`forktree`、`waitkill`，均通过内存回收自检 |
| Git 记录 | 在 `lab5` 分支提交了前置迁移和验收通过的实现 |

`testbss.c` 的越界提醒来自课程用例刻意安排的写越界。最终评分输出中另有不足一秒的文件时间戳提示，两类提醒都未中止验收。双 GDB 分支调试未执行。

### 5.2 测试结果图

图 1 为 QEMU 10.0.13 的课程评分复测日志摘录。图 2 为 64 MiB 配置下 `hello` 的启动与退出日志摘录。

![Lab5 课程评分复测日志摘录](./images/lab5-grade.png)

![Lab5 的 hello 用户程序复测日志摘录](./images/lab5-qemu.png)

---

## 六、实验总结与收获

### 对操作系统的理解

| 实验知识点 | 对应的 OS 原理 | 在本实验中的联系与边界 |
|------------|-----------------|------------------------|
| `ecall`、`sret`、`SPP` | 用户态与内核态、异常与特权级切换 | 硬件完成特权级切换，内核通过 Trap frame 和编号分发处理请求。调用号和结果都使用 `a0` 是本实验的 ABI 约定 |
| VMA、PTE 与用户栈 | 虚拟地址空间与访问保护 | VMA 记录合法区间与权限，PTE 记录逐页映射和权限。用户指针检查结合这两层，并检查栈底保护页 |
| `context` 与 Trap frame | 进程切换和执行现场 | `switch_to()` 恢复进程调度时所需的寄存器。Trap 返回路径依据另一份帧恢复目标 PC、用户栈和特权级 |
| `fork()` 与 `exec` | 进程创建和映像替换 | `fork()` 创建有独立 PID 的子进程。`exec` 让现有进程改用新映像并从新入口执行，PID 保持原值 |
| `exit()` 与 `wait()` | 进程状态转换与资源回收 | 子进程先释放其地址空间并保留退出码，父进程等待后回收其内核栈和 PCB。两者衔接使退出状态可被读取 |
| `need_resched`、时钟中断 | 抢占与主动让出 | 时钟中断或 `yield` 提出调度请求，在返回用户态前处理。调度器沿用实验框架中的链表遍历策略 |

本实验未覆盖按路径从文件系统装载、动态链接、按需分页和换页、多核并行调度，以及完整的信号和进程间通信。写时复制属于扩展练习，本实验中的普通 `fork()` 直接复制已映射用户页。

参考资料为《riscv64-ucore 操作系统实验指导书》Lab5 第 4–9 页和第 13–36 页，以及本次实验使用的源码和验收日志。
