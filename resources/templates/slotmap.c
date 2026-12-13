// @cviz layout multiarray
// @cviz link slots.index -> dense #38bdf8
// @cviz link erase -> slots #fbbf24
#include <stdio.h>

typedef struct Slot {
    int index;
    int gen;
} Slot;

int main(void) {
    Slot slots[4] = {{0, 1}, {1, 1}, {-1, 1}, {-1, 1}};
    int dense[4] = {100, 200, 0, 0};
    int erase[4] = {0, 1, -1, -1};
    int size = 2;
    printf("SlotMap size=%d, dense[0]=%d\n", size, dense[0]);
    return 0;
}
