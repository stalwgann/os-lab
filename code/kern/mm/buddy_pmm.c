#include <buddy_pmm.h>
#include <list.h>
#include <stdio.h>

//lab2 function2-3 2411127
#define BUDDY_MAX_ORDER 15

static list_entry_t buddy_lists[BUDDY_MAX_ORDER + 1];
static size_t buddy_nr_free;

static unsigned int
buddy_order(size_t n) {
    unsigned int order = 0;
    while (((size_t)1 << order) < n && order < BUDDY_MAX_ORDER) {
        order++;
    }
    return order;
}

/* 回收空闲块，并在同阶伙伴空闲时逐级合并。 */
static void
buddy_release_block(struct Page *base, unsigned int order) {
    size_t index = base - pages;

    while (order < BUDDY_MAX_ORDER) {
        size_t block_size = (size_t)1 << order;
        size_t other_index = index ^ block_size;
        if (other_index + block_size > npage - nbase) {
            break;
        }

        struct Page *other = pages + other_index;
        if (!PageProperty(other) || other->property != block_size) {
            break;
        }

        list_del(&other->page_link);
        ClearPageProperty(other);
        other->property = 0;
        if (other_index < index) {
            index = other_index;
        }
        order++;
    }

    base = pages + index;
    base->property = (size_t)1 << order;
    SetPageProperty(base);
    list_add(&buddy_lists[order], &base->page_link);
}

static void
buddy_init(void) {
    for (unsigned int order = 0; order <= BUDDY_MAX_ORDER; order++) {
        list_init(&buddy_lists[order]);
    }
    buddy_nr_free = 0;
}

static void
buddy_init_memmap(struct Page *base, size_t n) {
    assert(n > 0);
    assert(base >= pages && base + n <= pages + (npage - nbase));

    for (struct Page *p = base; p != base + n; p++) {
        assert(PageReserved(p));
        p->flags = 0;
        p->property = 0;
        set_page_ref(p, 0);
        list_init(&p->page_link);
    }
    buddy_nr_free += n;

    /* 将可用区间拆成按各自大小对齐、页数为二次幂的块。 */
    while (n > 0) {
        size_t index = base - pages;
        unsigned int order = 0;
        while (order < BUDDY_MAX_ORDER) {
            size_t next_size = (size_t)1 << (order + 1);
            if (next_size > n || index % next_size != 0) {
                break;
            }
            order++;
        }

        size_t block_size = (size_t)1 << order;
        buddy_release_block(base, order);
        base += block_size;
        n -= block_size;
    }
}

static struct Page *
buddy_alloc_pages(size_t n) {
    assert(n > 0);
    if (n > ((size_t)1 << BUDDY_MAX_ORDER)) {
        return NULL;
    }

    unsigned int target = buddy_order(n);
    size_t block_size = (size_t)1 << target;
    if (block_size > buddy_nr_free) {
        return NULL;
    }

    unsigned int order = target;
    while (order <= BUDDY_MAX_ORDER &&
           list_empty(&buddy_lists[order])) {
        order++;
    }
    if (order > BUDDY_MAX_ORDER) {
        return NULL;
    }

    struct Page *base =
        le2page(list_next(&buddy_lists[order]), page_link);
    list_del(&base->page_link);
    ClearPageProperty(base);
    base->property = 0;

    /* 每次保留左半块继续拆分，将右半块加入对应阶的空闲链表。 */
    while (order > target) {
        order--;
        struct Page *right = base + ((size_t)1 << order);
        right->property = (size_t)1 << order;
        SetPageProperty(right);
        list_add(&buddy_lists[order], &right->page_link);
    }

    /* 首页保留实际分配页数，供释放时校验和完整回收。 */
    base->property = block_size;
    buddy_nr_free -= block_size;
    return base;
}

static void
buddy_free_pages(struct Page *base, size_t n) {
    assert(n > 0 && n <= ((size_t)1 << BUDDY_MAX_ORDER));

    unsigned int order = buddy_order(n);
    size_t block_size = (size_t)1 << order;
    assert(base >= pages &&
           base + block_size <= pages + (npage - nbase));
    assert(!PageProperty(base) && base->property == block_size);
    assert((size_t)(base - pages) % block_size == 0);

    for (struct Page *p = base; p != base + block_size; p++) {
        assert(!PageReserved(p) && !PageProperty(p));
        p->flags = 0;
        p->property = 0;
        set_page_ref(p, 0);
        list_init(&p->page_link);
    }

    buddy_nr_free += block_size;
    buddy_release_block(base, order);
}

static size_t
buddy_nr_free_pages(void) {
    return buddy_nr_free;
}

const struct pmm_manager buddy_pmm_manager = {
    .name = "buddy_pmm_manager",
    .init = buddy_init,
    .init_memmap = buddy_init_memmap,
    .alloc_pages = buddy_alloc_pages,
    .free_pages = buddy_free_pages,
    .nr_free_pages = buddy_nr_free_pages,
    .check = buddy_pmm_check,
};

//lab2 function2-3 2411127: Buddy 独立自检
void
buddy_pmm_check(void) {
    size_t original_free = buddy_nr_free_pages();
    struct Page *arena = buddy_alloc_pages(16);
    assert(arena != NULL);
    assert(buddy_nr_free_pages() == original_free - 16);

    /*
     * 暂时隔离一个 16 页测试区。
     * 隐藏外部空闲块，防止它们参与测试区内的伙伴合并。
     */
    list_entry_t saved[BUDDY_MAX_ORDER + 1];
    size_t saved_free = buddy_nr_free;

    for (unsigned int i = 0; i <= BUDDY_MAX_ORDER; i++) {
        saved[i] = buddy_lists[i];
        for (list_entry_t *le = list_next(&buddy_lists[i]);
             le != &buddy_lists[i]; le = list_next(le)) {
            ClearPageProperty(le2page(le, page_link));
        }
        list_init(&buddy_lists[i]);
    }
    buddy_nr_free = 0;
    buddy_free_pages(arena, 16);
    assert(buddy_nr_free_pages() == 16);

    /* 检查申请取整、块对齐、互不重叠，以及按原始申请量释放。 */
    const size_t requests[3] = {1, 3, 5};
    const size_t actual[3] = {1, 4, 8};
    struct Page *blocks[3];
    size_t remaining = 16;


    /*检查是否成功，是否越界*/
    for (unsigned int i = 0; i < 3; i++) {
        blocks[i] = buddy_alloc_pages(requests[i]);
        assert(blocks[i] != NULL);
        assert(blocks[i] >= arena &&
               blocks[i] + actual[i] <= arena + 16);
    /*检查对齐和分配状态*/
        assert((size_t)(blocks[i] - pages) % actual[i] == 0);
        assert(!PageProperty(blocks[i]) &&
               blocks[i]->property == actual[i]);
    /*检查实际扣除的页数*/
        remaining -= actual[i];
        assert(buddy_nr_free_pages() == remaining);
    /*检查块之间是否重叠*/
        for (unsigned int j = 0; j < i; j++) {
            assert(blocks[i] + actual[i] <= blocks[j] ||
                   blocks[j] + actual[j] <= blocks[i]);
        }
    }
    /*按原始申请量释放，检查全部归还*/
    buddy_free_pages(blocks[1], requests[1]);
    buddy_free_pages(blocks[0], requests[0]);
    buddy_free_pages(blocks[2], requests[2]);
    assert(buddy_nr_free_pages() == 16);

    /* 检查内存耗尽后的分配失败，以及两个空闲伙伴的合并。 */
    
    /*耗尽测试区*/
    struct Page *left = buddy_alloc_pages(8);
    struct Page *right = buddy_alloc_pages(8);

    assert(left == arena && right == arena + 8);
    assert(buddy_nr_free_pages() == 0);
    assert(buddy_alloc_pages(1) == NULL);

    /*释放左半，尝试申请16页，预计失败*/
    buddy_free_pages(left, 8);
    assert(buddy_alloc_pages(16) == NULL);
    assert(buddy_nr_free_pages() == 8);

    buddy_free_pages(right, 8);
    assert(buddy_nr_free_pages() == 16);

    /* 8 个互相分隔的空闲页，无法满足连续 2 页的分配请求。 */
    
    /*申请16个单页，只释放偶数页*/
    struct Page *units[16];

    for (unsigned int i = 0; i < 16; i++) {
        units[i] = buddy_alloc_pages(1);
        assert(units[i] == arena + i);
    }
    for (unsigned int i = 0; i < 16; i += 2) {
        buddy_free_pages(units[i], 1);
    }

    /*验证总量够用，申请仍然失败*/
    assert(buddy_nr_free_pages() == 8);
    assert(buddy_alloc_pages(2) == NULL);
    assert(buddy_nr_free_pages() == 8);

    /*释放奇数页*/
    for (unsigned int i = 1; i < 16; i += 2) {
        buddy_free_pages(units[i], 1);
    }

    assert(buddy_nr_free_pages() == 16);

    /* 检查超出最大分配大小的请求 */
    assert(buddy_alloc_pages(
               ((size_t)1 << BUDDY_MAX_ORDER) + 1) == NULL);
    assert(buddy_nr_free_pages() == 16);

    /* 从单页开始，必须完成四级合并才能恢复原来的 16 页块。 */
    assert(buddy_alloc_pages(16) == arena);
    assert(buddy_nr_free_pages() == 0);

    /* 恢复原有空闲链表与计数，并归还测试区。 */
    for (unsigned int i = 0; i <= BUDDY_MAX_ORDER; i++) {
        assert(list_empty(&buddy_lists[i]));
        buddy_lists[i] = saved[i];

        for (list_entry_t *le = list_next(&buddy_lists[i]);
             le != &buddy_lists[i]; le = list_next(le)) {
            SetPageProperty(le2page(le, page_link));
        }
    }

    buddy_nr_free = saved_free;
    buddy_free_pages(arena, 16);
    assert(buddy_nr_free_pages() == original_free);

    cprintf("buddy_pmm_check() succeeded!\n");
}