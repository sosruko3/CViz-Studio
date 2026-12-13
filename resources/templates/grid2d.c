// @cviz layout grid2d
#include <stdio.h>

int main(void) {
    int grid[4][4] = {
        {1, 0, 1, 0},
        {0, 1, 1, 0},
        {1, 1, 0, 1},
        {0, 0, 1, 1}
    };
    int r = 1, c = 2;
    printf("grid[%d][%d] = %d\n", r, c, grid[r][c]);
    return 0;
}
