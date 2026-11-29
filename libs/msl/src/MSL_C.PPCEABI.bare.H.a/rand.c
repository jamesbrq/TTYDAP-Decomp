static unsigned long next = 1;

void srand(unsigned long seed) {
    next = seed;
}

int rand(void) {
    next = next * 1103515245 + 12345;
    return (next >> 16) & 0x7FFF;
}

#ifdef AP_MOD
/** AP: the generator's state, so the AP code's seeded shuffles at boot can give the game its sequence back
 *  (src/ap/ap_item_data.c, ap_sound.c: they srand the seed's value, shuffle, then srand this). */
unsigned long ap_randGetSeed(void) {
    return next;
}
#endif
