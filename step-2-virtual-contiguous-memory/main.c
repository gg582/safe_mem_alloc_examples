#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define KB(x) ((size_t)(x) * 1024ULL)
#define MB(x) (KB(x) * 1024ULL)

typedef struct {
    uint8_t *base;
    size_t reserved_bytes;
    size_t committed_bytes;
    size_t offset;
    size_t commit_chunk;
} VirtualArena;

static void crash(const char *msg) {
    perror(msg);
    exit(1);
}

static void init_virtual_arena(VirtualArena *arena, size_t reserve_bytes, size_t commit_chunk) {
    arena->base = mmap(NULL, reserve_bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (arena->base == MAP_FAILED) {
        crash("mmap reserve failed");
    }

    arena->reserved_bytes = reserve_bytes;
    arena->committed_bytes = 0;
    arena->offset = 0;
    arena->commit_chunk = commit_chunk;
}

static void commit_up_to(VirtualArena *arena, size_t need) {
    while (arena->committed_bytes < need) {
        size_t chunk = arena->commit_chunk;
        if (arena->committed_bytes + chunk > arena->reserved_bytes) {
            chunk = arena->reserved_bytes - arena->committed_bytes;
        }

        if (chunk == 0) {
            fprintf(stderr, "virtual arena exhausted\n");
            exit(1);
        }

        void *target = arena->base + arena->committed_bytes;
        void *result = mmap(target, chunk, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (result == MAP_FAILED) {
            crash("mmap commit failed");
        }

        arena->committed_bytes += chunk;
    }
}

static void *virtual_alloc(VirtualArena *arena, size_t size) {
    size = (size + 7) & ~((size_t)7); // align to 8 bytes
    size_t end = arena->offset + size;
    if (end > arena->reserved_bytes) {
        return NULL;
    }

    commit_up_to(arena, end);
    void *addr = arena->base + arena->offset;
    arena->offset = end;
    return addr;
}

static void describe_arena(const VirtualArena *arena, const char *label) {
    printf("[%s] reserved=%zu KB committed=%zu KB used=%zu KB\n",
           label,
           arena->reserved_bytes / 1024,
           arena->committed_bytes / 1024,
           arena->offset / 1024);
}

int main(void) {
    VirtualArena arena;
    size_t page_size = (size_t)sysconf(_SC_PAGESIZE);

    // Reserve 32MB of contiguous virtual address space but only commit 4 pages at a time.
    init_virtual_arena(&arena, MB(32), page_size * 4);
    describe_arena(&arena, "after reserve");

    int *a = (int *)virtual_alloc(&arena, sizeof(int));
    int *b = (int *)virtual_alloc(&arena, sizeof(int));
    describe_arena(&arena, "after small allocations");

    for (int i = 0; i < 1024; i++) {
        int *chunk = (int *)virtual_alloc(&arena, sizeof(int) * 64);
        if (!chunk) {
            fprintf(stderr, "allocation failed at iteration %d\n", i);
            break;
        }
        chunk[0] = i;
    }
    describe_arena(&arena, "after chunk allocations");

    printf("Address of a=%p, b=%p (distance %zu bytes)\n", (void *)a, (void *)b,
           (size_t)((uint8_t *)b - (uint8_t *)a));
    printf("Contiguous virtual region: %p - %p\n", (void *)arena.base,
           (void *)(arena.base + arena.offset));

    // Touch the last committed page to show it is writable.
    uint8_t *last_byte = arena.base + arena.offset - 1;
    *last_byte = 0xAB;
    printf("Wrote 0xAB to last byte %p safely within reserved space.\n", (void *)last_byte);

    munmap(arena.base, arena.reserved_bytes);
    return 0;
}
