#include <stdio.h>
#include <string.h>
#include <pthread.h>


#include "storage.h"


unsigned long hash(char *str) {
    unsigned long h = 5381;
    int c;
    while ((c = *str++))
	h = ((h << 5) +h) + c;
    return h % HASH_SIZE;
}


