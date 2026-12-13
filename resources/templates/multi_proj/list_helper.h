#ifndef LIST_HELPER_H
#define LIST_HELPER_H

typedef struct Node {
    int val;
    struct Node *next;
} Node;

Node *pushFront(Node *head, int val);

#endif
