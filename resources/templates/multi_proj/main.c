#include <stdio.h>
#include "list_helper.h"

int main(void) {
    Node *head = NULL;
    head = pushFront(head, 30);
    head = pushFront(head, 20);
    head = pushFront(head, 10);
    printf("Head = %d\n", head->val);
    return 0;
}
