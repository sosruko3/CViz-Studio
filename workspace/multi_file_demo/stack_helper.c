#include <stdlib.h>
#include "stack_helper.h"

StackNode *pushNode(StackNode *top, int val) {
    StackNode *n = (StackNode *)malloc(sizeof(StackNode));
    n->data = val;
    n->next = top;
    return n;
}

StackNode *popNode(StackNode *top, int *outVal) {
    if (!top) return NULL;
    if (outVal) *outVal = top->data;
    StackNode *next = top->next;
    free(top);
    return next;
}
