#include <stdio.h>
#include <ulib.h>

static char page[4096] __attribute__((aligned(4096)));

int main(void) {
    cprintf("COW multi start\n");
    page[0] = 'A';
    int base = pgfault_num();
    for (int i = 0; i < 4; i++) {
        int pid = fork();
        if (pid == 0) {
            char val = 'a' + i;
            page[i] = val;
            int after = pgfault_num();
            cprintf("child%d pgfaults %d -> %d val=%c\n", i, base, after, page[i]);
            return 0;
        }
    }
    for (int i = 0; i < 4; i++) wait();
    if (page[0] != 'A') cprintf("parent corruption: %c\n", page[0]);
    cprintf("COW multi done, delta=%d\n", pgfault_num() - base);
    return 0;
}
