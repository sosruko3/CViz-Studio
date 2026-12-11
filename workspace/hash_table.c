// @cviz layout hashtable
#include <stdio.h>
#include <stdlib.h>

#define BUCKETS 5

typedef struct Entry {
    int key;
    struct Entry *next;
} Entry;

void insertHash(Entry *buckets[], int key) {
    int idx = key % BUCKETS;
    Entry *e = (Entry *)malloc(sizeof(Entry));
    e->key = key;
    e->next = buckets[idx];
    buckets[idx] = e;
}

int main(void) {
    Entry *buckets[BUCKETS] = {NULL};
    int keys[] = {12, 22, 7, 15, 27, 4};
    for (int i = 0; i < 6; i++) {
        insertHash(buckets, keys[i]);
    }
    printf("Inserted 6 keys into %d buckets\n", BUCKETS);
    return 0;
}
