#include <stdio.h>
#include <stdlib.h>

// Recursive işlemler,
// Tüm düğümleri yazdır
// Seviyedekileri yazdır
// Değer ara
// İç düğümleri ara
// yaprakların sayısını bulma


// Binary Search Tree
// Veriler sıralı
// Arama hızlı
// Solda küçükler
// Sağda büyükler



typedef struct Node {
    int data;
    struct Node *left;
    struct Node *right;
} Node;

Node *newNode(int x) {
    Node* yeni = (Node *)malloc(sizeof(Node));
    yeni->data = x;
    yeni->left = NULL;
    yeni->right = NULL;
    return yeni;
}

int height(Node *root) {
    if (root == NULL) {
        return 0;
    }
    int lh = height(root->left);
    int rh = height(root->right);
    return (lh > rh ? lh : rh) + 1;
}

int countN(Node *root, int level) {
    if (root == NULL) {
        return 0;
    }
    if (level == 0) {
        return 1;
    }
    int lc = countN(root->left, level - 1);
    int rc = countN(root->right, level - 1);
    return lc + rc;
}

void innerP(Node* root) {
    if(root == NULL)
        return;
    if(root->left != NULL || root->right != NULL) {
        innerP(root->left);
        innerP(root->right);
        printf("%d\n",root->data);
    }
}

int yaprak(Node* root){
    if (root == NULL)
        return 0;   
    if (root->left == NULL && root->right == NULL)
    return 1;
    
    return (yaprak(root->left) + yaprak(root->right));
}

int findMax(Node* root) {
    if (root == NULL)
        return -1; 
        
    int max = root->data;
    int leftMax = findMax(root->left);
    int rightMax = findMax(root->right);
    if (leftMax > max) {
        max = leftMax;
    }
    else if(rightMax > max) {
        max = rightMax;
    }  
    return max;
}

void printNode(Node* dugum) {
    if (dugum == NULL) {
        return;
    }

    // Bunu detaylı incele
    // inorder şu anda.
    printNode(dugum->left);
    printf("%d\t",dugum->data);
    printNode(dugum->right);

}

void deleteTree(Node* root) {
    if (root == NULL) {
        return;
    }
    deleteTree(root->left);
    deleteTree(root->right);
    free(root);
    
}
// Binary Search Tree
// Arama İşlemi
// ------------------
// aradığımız değer daha büyük ise sağda
// aradığımız değer daha küçük ise solda aramamız lazım
Node* search(Node* root, int key) {
  if (root == NULL || root-> data == key) {
    return root;
  }
  if (root->data < key) {
    return search(root->right,key);
    // tek satır olduğundan stack oluşmaz?
  }
  else {
    return search(root->left,key);
  }
}

// BST ekleme işlemi
Node* insert(Node* root, int x) {
  if (root == NULL)
  return newNode(x);
  
  if (x < root->data) {
    root->left = insert(root->left,x);

  }
  else if(x > root->data) {
    root->right = insert(root->right,x);
  }
  return root;
}


int main(void) {
  Node* root = insert(NULL,4);
  insert(root,10);
  insert(root,3);
  insert(root,1);
  insert(root,15);
  insert(root,200);
  insert(root,4564);
  insert(root,5);
  insert(root,65);
  insert(root,234234);
    insert(root,444);
    insert(root,333);
    insert(root,222);
    insert(root,1111);
    insert(root,456456);
    insert(root,567567);
    insert(root,6565);
    insert(root,999);
    insert(root,4543);
    insert(root,2346);
  
    
  Node* istenen = search(root,10);
  //insert(root,222);
  printNode(root);
  return 0;
}