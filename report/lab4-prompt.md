# Lab4 实现提示词

以下文字用于按模块生成和审查实现。代码以 `lab4` 分支为准，各阶段测试结果在 `report/logs/lab4-*`。

## 0. 导入与迁移

> 从 `os-lab` 的 Lab3 快照建立 `lab4` 分支。导入课程提供的 Lab4 框架，检查 Lab2/Lab3 待补位置。将 `page_init()` 和 Best-Fit 接入 Lab4 物理页接口，保留框架的分配器检查函数。迁移 Lab3 中断/异常分支、`RESTORE_ALL` 和 `call trap`，保留 Lab4 的 `idt_init()`、`forkrets` 与线程退出行为。时钟分支设置下一次事件并计数，移除 Lab3 的自动关机阈值。交叉编译相关对象，记录结果。

## 1. 页表映射

> 读 `kern/mm/pmm.c`、`pmm.h` 和评分测试，补齐 `page_insert()` 与 `page_remove()`。覆盖无映射、同页更新权限、不同页替换、重复删除和页表分配失败。检查 Sv39 叶权限编码、物理页引用和 TLB 刷新顺序。保留评分测试。编译并运行 PMM 检查。

## 2. 线程创建

> 在 `kern/process/proc.c` 实现 `alloc_proc()`、`proc_init()`、`kernel_thread()`、`do_fork()`、`copy_thread()` 和 `copy_mm()`。复用 PID、哈希表和内核栈助手。`idleproc` 使用启动栈，`initproc` 走线程创建路径。核对 Trap frame 的 `s0`、`s1`、`epc`、`status` 和 `sp`，以及 `context.ra` 与 `forkrets` 的交接。错误路径按已分配的资源回收。运行进程创建检查。

## 3. 线程调度

> 实现 `cpu_idle()`、`schedule()`、`proc_run()` 和 `switch_to()`。调度器在双向循环链表中找可运行者并保留空闲退路。关闭本地中断后更新 `current` 和 Sv39 的 `satp`，刷新 TLB，按 `struct context` 顺序切换寄存器，再恢复原中断状态。保留 `do_exit()` 的框架行为。普通启动核对 `initproc` 输出，课程评分核对三个 PASS 和总分。
