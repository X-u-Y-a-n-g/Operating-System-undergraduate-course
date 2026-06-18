#include <stdio.h>
#include <ulib.h>

static char shared_page[4096] __attribute__((aligned(4096)));

int main(void)
{
    cprintf("COW smoke test start\n");
    shared_page[0] = 'P';

    int base_faults = pgfault_num();
    int pid = fork();
    if (pid == 0)
    {
        int before = pgfault_num();
        shared_page[0] = 'C';
        int after = pgfault_num();
        cprintf("child: pgfaults %d -> %d, value=%c\n", before, after, shared_page[0]);
        if (after - before < 1)
        {
            cprintf("child: COW fault missing\n");
            return -1;
        }
        return 0;
    }
    else if (pid > 0)
    {
        int code = 0;
        waitpid(pid, &code);
        if (shared_page[0] != 'P')
        {
            cprintf("parent: data corruption after child write: %c\n", shared_page[0]);
            return -2;
        }
        int delta = pgfault_num() - base_faults;
        if (delta < 1)
        {
            cprintf("parent: expected at least one COW fault, delta=%d\n", delta);
            return -3;
        }
        cprintf("COW smoke test passed (child exit %d)\n", code);
        return 0;
    }
    cprintf("fork failed\n");
    return -4;
}
