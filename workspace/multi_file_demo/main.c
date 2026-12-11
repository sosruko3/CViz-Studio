#include <stdio.h>
#include "stack_helper.h"

int main(void) {
    StackNode *top = NULL;
    top = pushNode(top, 10);
    top = pushNode(top, 20);
    top = pushNode(top, 30);

    int popped = 0;
    top = popNode(top, &popped);
    top = pushNode(top, 45);

    printf("Popped %d, new top = %d\n", popped, top->data);
    return 0;
}
