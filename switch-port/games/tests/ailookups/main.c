/* Runs the test on a stack below 4 GiB: the game's pointers have 32 bits. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <sys/mman.h>
int run(void);
static void* start(void* p) { *(int*)p = run(); return 0; }
int main(void)
{
    enum { SIZE = 4 << 20 };
    void* stack = mmap(0, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    pthread_attr_t a;
    pthread_t t;
    int r = 1;
    if (stack == MAP_FAILED) { perror("mmap"); return 1; }
    pthread_attr_init(&a);
    pthread_attr_setstack(&a, stack, SIZE);
    if (pthread_create(&t, &a, start, &r)) { puts("no thread"); return 1; }
    pthread_join(t, 0);
    return r;
}
