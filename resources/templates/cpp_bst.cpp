#include <iostream>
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
