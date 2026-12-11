// @cviz layout multiarray
// @cviz link slots.index -> dense #38bdf8
// @cviz link erase -> slots #fbbf24
#include <stdio.h>
#include <stdlib.h>

typedef struct Slot {
    int index;
    int gen;
} Slot;

typedef struct SlotMap {
    Slot *slots;
    int *dense;
    int *erase;
    int capacity;
    int size;
} SlotMap;

SlotMap *smCreate(int cap) {
    SlotMap *sm = (SlotMap *)malloc(sizeof(SlotMap));
    sm->capacity = cap;
    sm->size = 0;
    sm->slots = (Slot *)malloc(sizeof(Slot) * (size_t)cap);
    sm->dense = (int *)malloc(sizeof(int) * (size_t)cap);
    sm->erase = (int *)malloc(sizeof(int) * (size_t)cap);
    for (int i = 0; i < cap; i++) {
        sm->slots[i].index = -1;
        sm->slots[i].gen = 1;
        sm->dense[i] = 0;
        sm->erase[i] = -1;
    }
    return sm;
}

int smInsert(SlotMap *sm, int slotId, int val) {
    int d = sm->size++;
    sm->slots[slotId].index = d;
    sm->dense[d] = val;
    sm->erase[d] = slotId;
    return slotId;
}

void smRemove(SlotMap *sm, int slotId) {
    int d = sm->slots[slotId].index;
    int lastD = --sm->size;
    if (d != lastD) {
        int movedSlot = sm->erase[lastD];
        sm->dense[d] = sm->dense[lastD];
        sm->erase[d] = movedSlot;
        sm->slots[movedSlot].index = d;
    }
    sm->slots[slotId].index = -1;
    sm->slots[slotId].gen++;
    sm->erase[lastD] = -1;
}

int main(void) {
    SlotMap *sm = smCreate(4);
    smInsert(sm, 0, 100);
    smInsert(sm, 1, 200);
    smInsert(sm, 2, 300);
    smRemove(sm, 0);
    smInsert(sm, 3, 400);
    printf("SlotMap size=%d dense[0]=%d\n", sm->size, sm->dense[0]);
    free(sm->slots);
    free(sm->dense);
    free(sm->erase);
    free(sm);
    return 0;
}
