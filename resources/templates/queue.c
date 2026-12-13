// @cviz layout queue
#include <stdio.h>

int main(void) {
    int queue[5] = {10, 20, 30, 0, 0};
    int front = 0, rear = 2, size = 3;
    printf("front=%d rear=%d size=%d\n", queue[front], queue[rear], size);
    return 0;
}
