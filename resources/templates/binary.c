#include <stdio.h>
#include <stdlib.h>

typedef struct Node {
    int data;
    struct Node *left;
    struct Node *right;
} Node;

Node *newNode(int data) {
    Node *n = (Node *)calloc(1, sizeof(Node));
    n->data = data;
    return n;
}

int main(void) {
    Node *root = newNode(50);
    root->left = newNode(30);
    root->right = newNode(70);
    printf("Root = %d\n", root->data);
    return 0;
}
