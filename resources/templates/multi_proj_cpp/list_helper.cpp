#include "list_helper.hpp"

Node* pushFront(Node* head, int val) {
    return new Node{val, head};
}

void freeList(Node* head) {
    while (head) {
        Node* nxt = head->next;
        delete head;
        head = nxt;
    }
}
