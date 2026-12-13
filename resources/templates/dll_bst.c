#include <stdio.h>
#include <stdlib.h>

typedef struct Node {
    int data;
    struct Node *left;
    struct Node *right;
} Node;

static Node *newNode(int data) {
    Node *n = (Node *)calloc(1, sizeof(Node));
    n->data = data;
    return n;
}

static Node *dllToBST(Node **headRef, int n) {
    if (n <= 0) return NULL;
    Node *left = dllToBST(headRef, n / 2);
    Node *root = *headRef;
    root->left = left;
    *headRef = (*headRef)->right;
    root->right = dllToBST(headRef, n - n / 2 - 1);
    return root;
}

int main(void) {
    Node *head = NULL, *tail = NULL;
    for (int v = 10; v <= 50; v += 10) {
        Node *n = newNode(v);
        n->left = tail;
        if (tail) tail->right = n; else head = n;
        tail = n;
    }
    Node *cursor = head;
    Node *root = dllToBST(&cursor, 5);
    head = tail = NULL;
    printf("BST root = %d\n", root->data);
    return 0;
}
