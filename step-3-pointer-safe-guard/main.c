#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define ARENA_SIZE (1024 * 64)

typedef struct {
    uint8_t *base;
    size_t size;
    size_t offset;
} GuardedArena;

typedef struct {
    uint8_t *addr;
    size_t size;
    uint64_t guard;
} SafePointer;

static GuardedArena arena;

static uint64_t make_guard(uint8_t *addr, size_t size) {
    const uint64_t salt = 0x9E3779B185EBCA87ULL;
    return ((uint64_t)(uintptr_t)addr ^ salt) ^ (size * 0xD1B54A32D192ED03ULL);
}

static void init_arena(void) {
    arena.base = mmap(NULL, ARENA_SIZE, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (arena.base == MAP_FAILED) {
        perror("arena mmap failed");
        exit(1);
    }
    arena.size = ARENA_SIZE;
    arena.offset = 0;
}

static SafePointer safe_alloc(size_t size) {
    size = (size + 7) & ~((size_t)7);
    if (arena.offset + size > arena.size) {
        SafePointer null = {0};
        return null;
    }
    uint8_t *addr = arena.base + arena.offset;
    arena.offset += size;

    SafePointer sp = {
        .addr = addr,
        .size = size,
        .guard = make_guard(addr, size),
    };
    return sp;
}

static int safe_validate(const SafePointer *sp) {
    if (!sp->addr || sp->size == 0) {
        return 0;
    }
    uint8_t *start = arena.base;
    uint8_t *end = arena.base + arena.size;
    if (sp->addr < start || sp->addr + sp->size > end) {
        return 0;
    }
    return sp->guard == make_guard(sp->addr, sp->size);
}

static int safe_store_int(SafePointer *sp, int value) {
    if (!safe_validate(sp) || sp->size < sizeof(int)) {
        return 0;
    }
    memcpy(sp->addr, &value, sizeof(int));
    return 1;
}

static int safe_load_int(const SafePointer *sp, int *value) {
    if (!safe_validate(sp) || sp->size < sizeof(int)) {
        return 0;
    }
    memcpy(value, sp->addr, sizeof(int));
    return 1;
}

static void describe_pointer(const char *label, const SafePointer *sp) {
    printf("%s addr=%p size=%zu guard_ok=%s\n",
           label, (void *)sp->addr, sp->size,
           safe_validate(sp) ? "true" : "false");
}

int main(void) {
    init_arena();

    SafePointer numbers = safe_alloc(sizeof(int) * 4);
    describe_pointer("numbers", &numbers);

    if (!safe_store_int(&numbers, 1234)) {
        fprintf(stderr, "initial write failed\n");
        return 1;
    }

    int value = 0;
    if (safe_load_int(&numbers, &value)) {
        printf("Loaded value=%d\n", value);
    }

    // Tamper with the pointer as if a bug wrote beyond bounds.
    SafePointer corrupted = numbers;
    corrupted.addr += numbers.size + 8;
    describe_pointer("corrupted pointer", &corrupted);
    if (!safe_store_int(&corrupted, 42)) {
        printf("Safe guard blocked write via corrupted pointer\n");
    }

    // Tamper with guard to simulate memory corruption.
    SafePointer forged = numbers;
    forged.guard ^= 0x1111ULL;
    describe_pointer("forged pointer", &forged);
    if (!safe_load_int(&forged, &value)) {
        printf("Safe guard rejected forged guard value\n");
    }

    // Valid pointer arithmetic within bounds still works.
    SafePointer second = numbers;
    second.addr += sizeof(int);
    second.size -= sizeof(int);
    second.guard = make_guard(second.addr, second.size);
    safe_store_int(&second, 777);
    if (safe_load_int(&second, &value)) {
        printf("Updated second slot to %d safely\n", value);
    }

    munmap(arena.base, arena.size);
    return 0;
}
