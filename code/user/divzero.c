#include <stdio.h>
#include <ulib.h>

int zero;

int
main(void) {
    int quotient;
    // Use the RISC-V instruction directly because C division by zero is undefined.
    asm volatile("divw %0, %1, %2" : "=r" (quotient) : "r" (1), "r" (zero));
    cprintf("value is %d.\n", quotient);
    panic("FAIL: T.T\n");
}

