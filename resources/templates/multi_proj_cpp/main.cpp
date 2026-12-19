#include "list_helper.hpp"

int main() {
    Node* head = nullptr;
    head = pushFront(head, 30);
    head = pushFront(head, 20);
    head = pushFront(head, 10);
    freeList(head);
    head = nullptr;
    return 0;
}
