#include <stdio.h>
#include <ulib.h>

// Stress COW with multiple pages and multiple children.
// Each child writes a distinct pattern across its portion.

#define PAGES 16
#define PAGE_SIZE 4096

static char bigbuf[PAGES * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));

int main(void)
{
    cprintf("COW stress start: %d pages\n", PAGES);
    for (int i = 0; i < PAGES; i++)
    {
        bigbuf[i * PAGE_SIZE] = 'A' + i % 26;
    }

    int base_faults = pgfault_num();

    int children = 4;
    for (int c = 0; c < children; c++)
    {
        int pid = fork();
        if (pid == 0)
        {
            // child writes a chunk of pages
            for (int i = c; i < PAGES; i += children)
            {
                bigbuf[i * PAGE_SIZE] = 'a' + (i % 26);
            }
            int after = pgfault_num();
            cprintf("child%d faults delta=%d\n", c, after - base_faults);
            return 0;
        }
    }

    // parent waits and then verifies its view is unchanged
    for (int c = 0; c < children; c++)
    {
        wait();
    }

    int corrupt = 0;
    for (int i = 0; i < PAGES; i++)
    {
        char expect = 'A' + i % 26;
        if (bigbuf[i * PAGE_SIZE] != expect)
        {
            corrupt++;
            cprintf("corruption at page %d: %c\n", i, bigbuf[i * PAGE_SIZE]);
        }
    }

    int total_delta = pgfault_num() - base_faults;
    if (corrupt == 0)
    {
        cprintf("COW stress passed, total faults=%d\n", total_delta);
    }
    else
    {
        cprintf("COW stress FAILED, corrupt pages=%d\n", corrupt);
    }
    return corrupt ? -1 : 0;
}
