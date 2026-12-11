#include <stdio.h>
#include <stdlib.h>

/*
 * In-place Sorted Doubly Linked List (left = prev, right = next) -> Balanced BST!
 * Watch the flat horizontal DLL morph smoothly into a BST as pointers rewire.
 */
typedef struct Node {
    int data;
    struct Node *left;
    struct Node *right;
} Node;

static Node *newNode(int data) {
    Node *n = (Node *)malloc(sizeof(Node));
    n->data = data;
    n->left = NULL;
    n->right = NULL;
    return n;
}

static Node *dllToBSTRecur(Node **headRef, int n) {
    if (n <= 0) {
        return NULL;
    }
    Node *leftSub = dllToBSTRecur(headRef, n / 2);

    Node *root = *headRef;
    root->left = leftSub;
    *headRef = (*headRef)->right;

    root->right = dllToBSTRecur(headRef, n - n / 2 - 1);
    return root;
}

int main(void) {
    int vals[] = {10, 20, 30, 40, 50, 60, 70};
    Node *head = NULL;
    Node *tail = NULL;

    for (int i = 0; i < 7; i++) {
        Node *n = newNode(vals[i]);
        n->left = tail;
        if (tail) {
            tail->right = n;
        } else {
            head = n;
        }
        tail = n;
    }

    Node *cursor = head;
    Node *root = dllToBSTRecur(&cursor, 7);
    head = NULL;
    tail = NULL;

    printf("Converted balanced BST root = %d\n", root->data);
    return 0;
}
