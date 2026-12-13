// @cviz layout stack
#include <stdio.h>
#include <stdlib.h>

typedef struct Stack {
    int *array;
    int capacity;
    int top;
} Stack;

Stack *createStack(int cap) {
    Stack *s = (Stack *)malloc(sizeof(Stack));
    s->capacity = cap;
    s->top = -1;
    s->array = (int *)calloc((size_t)cap, sizeof(int));
    return s;
}

int main(void) {
    Stack *s = createStack(6);
    s->array[++s->top] = 10;
    s->array[++s->top] = 20;
    printf("Top = %d\n", s->array[s->top]);
    free(s->array);
    free(s);
    return 0;
}
