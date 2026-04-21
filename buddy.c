/* Simple buddy allocator implementation to satisfy the unit tests */
#include "buddy.h"
#include <stddef.h>

#define NULL ((void *)0)

/* Constants per README/tests */
#define MAXRANK 16
#define PAGE_SIZE (4096)

/* Global allocator state */
static char *base = NULL;          /* base address of managed memory */
static int total_pages = 0;        /* number of 4K pages */

/* Free lists: free_counts[r] holds number of free blocks of rank r (1..16) */
static int free_counts[MAXRANK + 1];

/* Mark arrays:
 * alloc_mark[i] = rank if an allocated block of that rank starts at page i, else 0.
 * free_mark[i]  = rank if a free block of that rank starts at page i, else 0.
 */
static unsigned char alloc_mark[1 << 16]; /* up to 65536 pages (256 MiB). */
static unsigned char free_mark[1 << 16];

/* Return the largest rank such that 2^(rank-1) divides idx. */
static int max_rank_for_index(int idx) {
    int tz = 0;
    if (idx == 0) return MAXRANK; /* at base we may host the largest block available */
    while ((idx & 1) == 0 && tz < 31) { tz++; idx >>= 1; }
    if (tz + 1 > MAXRANK) return MAXRANK;
    return tz + 1;
}

/* Compute buddy index for a block (idx, rank). */
static int buddy_index(int idx, int rank) {
    int size = 1 << (rank - 1);
    return idx ^ size;
}

int init_page(void *p, int pgcount) {
    base = (char *)p;
    total_pages = pgcount;
    for (int i = 0; i <= MAXRANK; ++i) free_counts[i] = 0;
    for (int i = 0; i < (int)sizeof(alloc_mark); ++i) alloc_mark[i] = 0;
    for (int i = 0; i < (int)sizeof(free_mark); ++i) free_mark[i] = 0;

    /* Decompose total_pages into aligned power-of-two blocks */
    int idx = 0;
    int remaining = total_pages;
    while (remaining > 0) {
        int chosen_r = 1;
        for (int r = MAXRANK; r >= 1; --r) {
            int size = 1 << (r - 1);
            if (size <= remaining && (idx % size) == 0 && (idx + size) <= total_pages) {
                chosen_r = r;
                break;
            }
        }
        free_mark[idx] = (unsigned char)chosen_r;
        free_counts[chosen_r] += 1;
        int step = 1 << (chosen_r - 1);
        idx += step;
        remaining -= step;
    }
    return OK;
}

void *alloc_pages(int rank) {
    if (rank < 1 || rank > MAXRANK) return ERR_PTR(-EINVAL);
    /* Find the smallest r >= rank with a free block */
    int r = rank;
    while (r <= MAXRANK && free_counts[r] == 0) r++;
    if (r > MAXRANK) return ERR_PTR(-ENOSPC);

    /* Find the lowest-address free block of rank r */
    int target_idx = -1;
    for (int i = 0; i < total_pages; ++i) {
        if (free_mark[i] == r) { target_idx = i; break; }
        /* skip ahead when possible */
    }
    if (target_idx < 0) return ERR_PTR(-ENOSPC);

    /* Remove that block from free list */
    free_mark[target_idx] = 0;
    free_counts[r] -= 1;

    /* Split down to requested rank */
    int cur_idx = target_idx;
    int cur_rank = r;
    while (cur_rank > rank) {
        int next_rank = cur_rank - 1;
        int half_size = 1 << (next_rank - 1);
        int right_idx = cur_idx + half_size;
        /* Right half becomes free of next_rank */
        free_mark[right_idx] = (unsigned char)next_rank;
        free_counts[next_rank] += 1;
        /* Left half continues */
        cur_rank = next_rank;
    }

    /* Allocate the final left block */
    alloc_mark[cur_idx] = (unsigned char)rank;
    return base + (size_t)cur_idx * PAGE_SIZE;
}

int return_pages(void *p) {
    if (p == NULL) return -EINVAL;
    if (base == NULL) return -EINVAL;
    ptrdiff_t delta = (char *)p - base;
    if (delta < 0 || (delta % PAGE_SIZE) != 0) return -EINVAL;
    int idx = (int)(delta / PAGE_SIZE);
    if (idx < 0 || idx >= total_pages) return -EINVAL;
    if (!alloc_mark[idx]) return -EINVAL; /* not an allocated head */

    int cur_idx = idx;
    int cur_rank = alloc_mark[idx];
    alloc_mark[idx] = 0;

    /* Coalesce upwards as long as buddy of same rank is free */
    while (cur_rank < MAXRANK) {
        int b = buddy_index(cur_idx, cur_rank);
        if (b < 0 || b >= total_pages) break;
        if (free_mark[b] != cur_rank) break; /* buddy not a free block of same rank */
        /* Remove buddy from free list */
        free_mark[b] = 0;
        free_counts[cur_rank] -= 1;
        /* New parent */
        cur_idx = (cur_idx < b) ? cur_idx : b;
        cur_rank += 1;
        /* continue to attempt further merges */
    }

    /* Insert the resulting free block */
    free_mark[cur_idx] = (unsigned char)cur_rank;
    free_counts[cur_rank] += 1;
    return OK;
}

int query_ranks(void *p) {
    if (p == NULL || base == NULL) return -EINVAL;
    ptrdiff_t delta = (char *)p - base;
    if (delta < 0 || (delta % PAGE_SIZE) != 0) return -EINVAL;
    int idx = (int)(delta / PAGE_SIZE);
    if (idx < 0 || idx >= total_pages) return -EINVAL;
    if (alloc_mark[idx]) return alloc_mark[idx];
    if (free_mark[idx]) return free_mark[idx];

    /* Not a head of any block: return maximum possible rank by alignment */
    int r = max_rank_for_index(idx);
    while (idx + (1 << (r - 1)) > total_pages) r--;
    if (r < 1) r = 1;
    if (r > MAXRANK) r = MAXRANK;
    return r;
}

int query_page_counts(int rank) {
    if (rank < 1 || rank > MAXRANK) return -EINVAL;
    return free_counts[rank];
}
