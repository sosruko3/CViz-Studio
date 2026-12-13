#include <stdlib.h>
#include "list_helper.h"

Node *pushFront(Node *head, int val) {
    Node *n = (Node *)malloc(sizeof(Node));
    n->val = val;
    n->next = head;
    return n;
}
