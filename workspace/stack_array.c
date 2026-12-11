#include <stdio.h>
#include <stdlib.h>

typedef struct Stack {
    int *array;
    int capacity;
    int top;
} Stack;

Stack *createStack(int capacity) {
    Stack *s = (Stack *)malloc(sizeof(Stack));
    s->capacity = capacity;
    s->top = -1;
    s->array = (int *)calloc((size_t)capacity, sizeof(int));
    return s;
}

void push(Stack *s, int val) {
    if (s->top + 1 >= s->capacity) return;
    s->array[++s->top] = val;
}

int pop(Stack *s) {
    if (s->top < 0) return -1;
    return s->array[s->top--];
}

int main(void) {
    Stack *s = createStack(6);
    push(s, 10);
    push(s, 25);
    push(s, 40);
    int topVal = pop(s);
    push(s, 99);
    printf("Popped %d, current top=%d\n", topVal, s->array[s->top]);
    free(s->array);
    free(s);
    return 0;
}
