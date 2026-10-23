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

/* Insert a free block and merge with its equal-size buddy. */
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

    /* Divide an arbitrary range into aligned power-of-two blocks. */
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

    /* Keep the left half and return each right half to its free list. */
    while (order > target) {
        order--;
        struct Page *right = base + ((size_t)1 << order);
        right->property = (size_t)1 << order;
        SetPageProperty(right);
        list_add(&buddy_lists[order], &right->page_link);
    }

    /* Retain the actual allocation size for free-time validation. */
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

//lab2 function2-3 2411127: independent Buddy tests
void
buddy_pmm_check(void) {
    size_t original_free = buddy_nr_free_pages();
    struct Page *arena = buddy_alloc_pages(16);
    assert(arena != NULL);
    assert(buddy_nr_free_pages() == original_free - 16);

    /*
     * Temporarily isolate a 16-page test area.
     * Hide other free blocks so they cannot merge into this area.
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

    /* Rounding, alignment, non-overlap and original-size freeing. */
    const size_t requests[3] = {1, 3, 5};
    const size_t actual[3] = {1, 4, 8};
    struct Page *blocks[3];
    size_t remaining = 16;

    for (unsigned int i = 0; i < 3; i++) {
        blocks[i] = buddy_alloc_pages(requests[i]);
        assert(blocks[i] != NULL);
        assert(blocks[i] >= arena &&
               blocks[i] + actual[i] <= arena + 16);
        assert((size_t)(blocks[i] - pages) % actual[i] == 0);
        assert(!PageProperty(blocks[i]) &&
               blocks[i]->property == actual[i]);

        remaining -= actual[i];
        assert(buddy_nr_free_pages() == remaining);

        for (unsigned int j = 0; j < i; j++) {
            assert(blocks[i] + actual[i] <= blocks[j] ||
                   blocks[j] + actual[j] <= blocks[i]);
        }
    }

    buddy_free_pages(blocks[1], requests[1]);
    buddy_free_pages(blocks[0], requests[0]);
    buddy_free_pages(blocks[2], requests[2]);
    assert(buddy_nr_free_pages() == 16);

    /* Exhaustion and merging two free buddies. */
    struct Page *left = buddy_alloc_pages(8);
    struct Page *right = buddy_alloc_pages(8);

    assert(left == arena && right == arena + 8);
    assert(buddy_nr_free_pages() == 0);
    assert(buddy_alloc_pages(1) == NULL);

    buddy_free_pages(left, 8);
    assert(buddy_alloc_pages(16) == NULL);
    assert(buddy_nr_free_pages() == 8);

    buddy_free_pages(right, 8);
    assert(buddy_nr_free_pages() == 16);

    /* Eight separated free pages cannot satisfy a two-page request. */
    struct Page *units[16];

    for (unsigned int i = 0; i < 16; i++) {
        units[i] = buddy_alloc_pages(1);
        assert(units[i] == arena + i);
    }
    for (unsigned int i = 0; i < 16; i += 2) {
        buddy_free_pages(units[i], 1);
    }

    assert(buddy_nr_free_pages() == 8);
    assert(buddy_alloc_pages(2) == NULL);
    assert(buddy_nr_free_pages() == 8);

    for (unsigned int i = 1; i < 16; i += 2) {
        buddy_free_pages(units[i], 1);
    }

    assert(buddy_nr_free_pages() == 16);
    assert(buddy_alloc_pages(
               ((size_t)1 << BUDDY_MAX_ORDER) + 1) == NULL);
    assert(buddy_nr_free_pages() == 16);

    /* All four levels must merge to recover the original block. */
    assert(buddy_alloc_pages(16) == arena);
    assert(buddy_nr_free_pages() == 0);

    /* Restore the original free lists and return the test area. */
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