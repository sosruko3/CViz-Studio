#include <stdio.h>
#include <stdlib.h>

typedef struct RBNode {
    int key;
    char color;
    struct RBNode *left;
    struct RBNode *right;
    struct RBNode *parent;
} RBNode;

RBNode *newRBNode(int key, char color) {
    RBNode *n = (RBNode *)calloc(1, sizeof(RBNode));
    n->key = key;
    n->color = color;
    return n;
}

int main(void) {
    RBNode *root = newRBNode(40, 'B');
    root->left = newRBNode(20, 'R');
    root->left->parent = root;
    printf("Root = %d (%c)\n", root->key, root->color);
    return 0;
}
