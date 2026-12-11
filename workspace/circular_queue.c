// @cviz layout queue
#include <stdio.h>

#define CAP 5

int main(void) {
    int queue[CAP] = {0, 0, 0, 0, 0};
    int front = 0, rear = -1, size = 0;

    for (int v = 10; v <= 40; v += 10) {
        rear = (rear + 1) % CAP;
        queue[rear] = v;
        size++;
    }

    // Pop 2 from front, then push 2 more to demonstrate circular wrap-around
    front = (front + 1) % CAP; size--;
    front = (front + 1) % CAP; size--;

    rear = (rear + 1) % CAP; queue[rear] = 50; size++;
    rear = (rear + 1) % CAP; queue[rear] = 60; size++;

    printf("Circular Queue front=%d rear=%d size=%d\n", queue[front], queue[rear], size);
    return 0;
}
