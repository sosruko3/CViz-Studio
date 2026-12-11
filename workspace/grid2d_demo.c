// @cviz layout grid2d
#include <stdio.h>

int main(void) {
    int grid[4][4] = {
        {1, 0, 0, 1},
        {1, 1, 0, 0},
        {0, 1, 1, 0},
        {0, 0, 1, 1}
    };
    int r = 0, c = 0;
    for (r = 0; r < 4; r++) {
        for (c = 0; c < 4; c++) {
            if (grid[r][c] == 1) {
                grid[r][c] = (r + 1) * 10 + c;
            }
        }
    }
    r = 2; c = 2;
    printf("Visited grid[%d][%d] = %d\n", r, c, grid[r][c]);
    return 0;
}
