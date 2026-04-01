#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/mman.h>

#define PAGE_SIZE 8192         // Go의 기본 페이지 크기 (8KB)
#define ARENA_SIZE (1024 * 64) // 64KB 아레나
#define CLASS_SIZE 16          // 16바이트 단위 크기 클래스 예시

// 메모리 블록을 관리하는 스팬(Span) 구조체 단순화
typedef struct Span {
    uint8_t *start_addr;
    uint32_t object_size;
    uint32_t next_free_index;
    uint32_t max_objects;
} Span;

typedef struct {
    void *arena_start;
    Span *small_span;
} MiniGoAllocator;

MiniGoAllocator g_alloc;

// 1. 초기화: OS로부터 가상 메모리 주소 공간 확보 (Arena)
void init_allocator() {
    // 실제 Go처럼 mmap을 사용하여 연속된 가상 메모리를 확보
    g_alloc.arena_start = mmap(NULL, ARENA_SIZE, PROT_READ | PROT_WRITE,
                               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (g_alloc.arena_start == MAP_FAILED) {
        perror("mmap failed");
        exit(1);
    }

    // 관리용 Span 객체 생성
    g_alloc.small_span = (Span *)malloc(sizeof(Span));
    g_alloc.small_span->start_addr = (uint8_t *)g_alloc.arena_start;
    g_alloc.small_span->object_size = CLASS_SIZE;
    g_alloc.small_span->next_free_index = 0;
    g_alloc.small_span->max_objects = ARENA_SIZE / CLASS_SIZE;
}

// 2. 할당: mcache의 동작을 단순화한 로직
void* mini_malloc(size_t size) {
    if (size > CLASS_SIZE) {
        return NULL; // 이 예제에서는 16바이트 초과는 처리하지 않음
    }

    Span *s = g_alloc.small_span;
    if (s->next_free_index < s->max_objects) {
        // 가상 메모리 내의 특정 위치를 잘라서 반환
        void *addr = s->start_addr + (s->next_free_index * s->object_size);
        s->next_free_index++;
        return addr;
    }

    return NULL;
}

int main() {
    init_allocator();

    // 할당 테스트
    int *p1 = (int *)mini_malloc(sizeof(int));
    int *p2 = (int *)mini_malloc(sizeof(int));

    if (p1) {
        *p1 = 100;
        printf("Allocated p1 at %p, value: %d\n", (void*)p1, *p1);
    }

    if (p2) {
        *p2 = 200;
        printf("Allocated p2 at %p, value: %d\n", (void*)p2, *p2);
        printf("Distance between p1 and p2: %ld bytes\n", (uint8_t*)p2 - (uint8_t*)p1);
    }

    return 0;
}
