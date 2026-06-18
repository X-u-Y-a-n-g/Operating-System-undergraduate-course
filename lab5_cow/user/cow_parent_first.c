#include <stdio.h>
#include <ulib.h>

static char page[4096] __attribute__((aligned(4096)));

int main(void) {
    page[0] = 'P';
    page[1] = 'Q';
    int pid = fork();
    if (pid == 0) {
        page[0] = 'C';
        cprintf("child sees %c%c\n", page[0], page[1]);
        return 0;
    }
    wait();
    cprintf("parent still %c%c\n", page[0], page[1]);
    return 0;
}
