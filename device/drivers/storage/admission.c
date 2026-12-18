// SPDX-License-Identifier: MIT
// Host-only test of the actual HIDDEN1 FAT32 and NTFS admission predicates.
#include <stdio.h>
#include <assert.h>
#include "N976nUfsScope.c"

#if defined(_KERNEL_MODE) || defined(NDEBUG)
#error Run only as an ordinary host test with assertions enabled.
#endif

int main(void) {
    unsigned char sectors[4][4096];
    SYSTEM_BPB current, previous;
    assert(fread(sectors, 1, sizeof(sectors), stdin) == sizeof(sectors));
    assert(system_boot(sectors[0], &current));
    assert(system_boot(sectors[1], &previous));
    assert(memcmp(&current, &previous, sizeof(current)) == 0);
    assert(boot(sectors[2]));
    assert(boot(sectors[3]));

    sectors[0][67] ^= 1;
    assert(!system_boot(sectors[0], &current));
    sectors[1][66] ^= 1;
    assert(!system_boot(sectors[1], &current));
    for (unsigned offset = 3; offset < 80; ++offset) {
        sectors[2][offset] ^= 1;
        assert(!boot(sectors[2]));
        sectors[2][offset] ^= 1;
    }
    sectors[3][510] ^= 1;
    assert(!boot(sectors[3]));
    puts("HIDDEN1 C admission accepted both pairs and rejected 80 mutations.");
    return 0;
}
