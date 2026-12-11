#include "backend/StarterTemplates.hpp"

namespace cviz {

QVector<StarterTemplate> defaultStarterTemplates() {
    return {
        {
            "binary",
            "Binary Tree / BST / AVL (.c)",
            ".c",
            R"(#include <stdio.h>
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
)"
        },
        {
            "rbtree",
            "Red-Black / Parent-Pointer Tree (.c)",
            ".c",
            R"(#include <stdio.h>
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
)"
        },
        {
            "dll_bst",
            "In-Place DLL -> Balanced BST (.c)",
            ".c",
            R"(#include <stdio.h>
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
)"
        },
        {
            "slotmap",
            "Slot Map (Multi-Array + Index Links) (.c)",
            ".c",
            R"(// @cviz layout multiarray
// @cviz link slots.index -> dense #38bdf8
// @cviz link erase -> slots #fbbf24
#include <stdio.h>

typedef struct Slot {
    int index;
    int gen;
} Slot;

int main(void) {
    Slot slots[4] = {{0, 1}, {1, 1}, {-1, 1}, {-1, 1}};
    int dense[4] = {100, 200, 0, 0};
    int erase[4] = {0, 1, -1, -1};
    int size = 2;
    printf("SlotMap size=%d, dense[0]=%d\n", size, dense[0]);
    return 0;
}
)"
        },
        {
            "queue",
            "Circular Queue (.c)",
            ".c",
            R"(// @cviz layout queue
#include <stdio.h>

int main(void) {
    int queue[5] = {10, 20, 30, 0, 0};
    int front = 0, rear = 2, size = 3;
    printf("front=%d rear=%d size=%d\n", queue[front], queue[rear], size);
    return 0;
}
)"
        },
        {
            "stack",
            "Dynamic Array Stack (.c)",
            ".c",
            R"(// @cviz layout stack
#include <stdio.h>
#include <stdlib.h>

typedef struct Stack {
    int *array;
    int capacity;
    int top;
} Stack;

Stack *createStack(int cap) {
    Stack *s = (Stack *)malloc(sizeof(Stack));
    s->capacity = cap;
    s->top = -1;
    s->array = (int *)calloc((size_t)cap, sizeof(int));
    return s;
}

int main(void) {
    Stack *s = createStack(6);
    s->array[++s->top] = 10;
    s->array[++s->top] = 20;
    printf("Top = %d\n", s->array[s->top]);
    free(s->array);
    free(s);
    return 0;
}
)"
        },
        {
            "grid2d",
            "2D Grid / Adjacency Matrix (.c)",
            ".c",
            R"(// @cviz layout grid2d
#include <stdio.h>

int main(void) {
    int grid[4][4] = {
        {1, 0, 1, 0},
        {0, 1, 1, 0},
        {1, 1, 0, 1},
        {0, 0, 1, 1}
    };
    int r = 1, c = 2;
    printf("grid[%d][%d] = %d\n", r, c, grid[r][c]);
    return 0;
}
)"
        },
        {
            "multi_proj",
            "Multi-File C Project (main.c + helper.h/c)",
            "proj",
            ""
        },
        {
            "cpp_bst",
            "C++20 unique_ptr BST + vector (.cpp)",
            ".cpp",
            R"(#include <iostream>
#include <memory>
#include <vector>

struct Node {
    int val;
    std::unique_ptr<Node> left;
    std::unique_ptr<Node> right;
    explicit Node(int v) : val(v) {}
};

int main() {
    auto root = std::make_unique<Node>(40);
    root->left = std::make_unique<Node>(20);
    root->right = std::make_unique<Node>(60);
    std::vector<int> keys = {40, 20, 60};
    std::cout << "Root = " << root->val << " (" << keys.size() << ")\n";
    return 0;
}
)"
        },
        {
            "blank_c",
            "Blank C17 File (.c)",
            ".c",
            "#include <stdio.h>\n#include <stdlib.h>\n\nint main(void) {\n    printf(\"Ready!\\n\");\n    return 0;\n}\n"
        },
        {
            "blank_cpp",
            "Blank C++20 File (.cpp)",
            ".cpp",
            "#include <iostream>\n\nint main() {\n    std::cout << \"Ready!\\n\";\n    return 0;\n}\n"
        },
    };
}

QList<QPair<QString, QString>> multiFileStarterFiles() {
    return {
        {
            "list_helper.h",
            "#ifndef LIST_HELPER_H\n#define LIST_HELPER_H\n\ntypedef struct Node {\n    int val;\n    struct Node *next;\n} Node;\n\nNode *pushFront(Node *head, int val);\n\n#endif\n"
        },
        {
            "list_helper.c",
            "#include <stdlib.h>\n#include \"list_helper.h\"\n\nNode *pushFront(Node *head, int val) {\n    Node *n = (Node *)malloc(sizeof(Node));\n    n->val = val;\n    n->next = head;\n    return n;\n}\n"
        },
        {
            "main.c",
            "#include <stdio.h>\n#include \"list_helper.h\"\n\nint main(void) {\n    Node *head = NULL;\n    head = pushFront(head, 30);\n    head = pushFront(head, 20);\n    head = pushFront(head, 10);\n    printf(\"Head = %d\\n\", head->val);\n    return 0;\n}\n"
        },
    };
}

} // namespace cviz
