#ifndef TREE_H
#define TREE_H

#include <stddef.h>
#include <sys/types.h>

typedef struct Node {
    int id;
    pid_t pid;
    char endpoint[128];

    struct Node* left;
    struct Node* right;
} Node;

Node* tree_find(Node* root, int id);
Node** tree_find_slot(Node** root, int id);

size_t tree_size(Node* root);
size_t tree_route(Node* root, int id, int* route, size_t capacity);

Node** tree_next_slot(Node** root, Node** parent);
Node** tree_last_slot(Node** root);

void tree_destroy(Node* root);

#endif