#include <iostream>
#include <memory>
#include <vector>

struct Node {
    int val;
    std::unique_ptr<Node> left;
    std::unique_ptr<Node> right;
    explicit Node(int v) : val(v) {}
};

void insert(std::unique_ptr<Node>& root, int v) {
    if (!root) {
        root = std::make_unique<Node>(v);
        return;
    }
    if (v < root->val) insert(root->left, v);
    else if (v > root->val) insert(root->right, v);
}

int main() {
    std::ios::sync_with_stdio(false);
    std::unique_ptr<Node> root;
    std::vector<int> keys = {40, 20, 60, 10, 30};

    for (int k : keys) {
        insert(root, k);
    }

    std::cout << "C++20 BST root = " << root->val << "\n";
    return 0;
}
