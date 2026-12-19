#pragma once

struct Node {
    int data;
    Node* next;
};

Node* pushFront(Node* head, int val);
void freeList(Node* head);
