/* minimal <string.h> for the freestanding 68000 build (implementations in md/rt.c) */
#ifndef MD_STRING_H
#define MD_STRING_H
typedef __SIZE_TYPE__ size_t;
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
#endif
