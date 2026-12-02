#include "tree.h"
#include <stdlib.h>

Node** tree_find_slot(Node** root, int id) {
    if (!*root) {
        return NULL;
    }

    if ((*root)->id == id) {
        return root;
    }

    Node** found = tree_find_slot(&(*root)->left, id);

    if (found) {
        return found;
    }

    return tree_find_slot(&(*root)->right, id);
}

Node* tree_find(Node* root, int id) {
    Node** slot = tree_find_slot(&root, id);

    return slot ? *slot : NULL;
}

size_t tree_size(Node* root) {
    if (!root) {
        return 0;
    }

    return 1 + tree_size(root->left) + tree_size(root->right);
}

Node** tree_next_slot(Node** root, Node** parent) {
    *parent = NULL;

    Node** slot = root;

    while (*slot) {
        Node* current = *slot;
        *parent = current;

        if (tree_size(current->left) <= tree_size(current->right)) {
            slot = &current->left;
        } else {
            slot = &current->right;
        }
    }

    return slot;
}

Node** tree_last_slot(Node** root) {
    if (!*root) {
        return NULL;
    }

    Node** slot = root;

    while ((*slot)->left || (*slot)->right) {
        Node* current = *slot;

        if (tree_size(current->left) > tree_size(current->right)) {
            slot = &current->left;
        } else {
            slot = &current->right;
        }
    }

    return slot;
}

size_t tree_route(Node* root, int id, int* route, size_t capacity) {
    if (!root || capacity == 0) {
        return 0;
    }

    route[0] = root->id;

    if (root->id == id) {
        return 1;
    }

    size_t length = tree_route(root->left, id, route + 1, capacity - 1);

    if (length == 0) {
        length = tree_route(root->right, id, route + 1, capacity - 1);
    }

    return length ? length + 1 : 0;
}

void tree_destroy(Node* root) {
    if (!root) {
        return;
    }

    tree_destroy(root->left);
    tree_destroy(root->right);

    free(root);
}