#ifndef STACK_HELPER_H
#define STACK_HELPER_H

typedef struct StackNode {
    int data;
    struct StackNode *next;
} StackNode;

StackNode *pushNode(StackNode *top, int val);
StackNode *popNode(StackNode *top, int *outVal);

#endif
