#pragma once
#include <cstdint>
#include <cstddef>
struct Index;
using Cancel = bool (*)(uintptr_t);
extern "C" {
int rf_equal(const char *,const char *,Cancel,uintptr_t);
bool rf_groups(const char *const *,size_t,int64_t *,Cancel,uintptr_t);
intptr_t rf_walk(const char *,Cancel,uintptr_t,void (*)(uintptr_t,const unsigned char *,size_t,uint8_t,uint64_t),uintptr_t);
Index *rf_index();
void rf_free(Index *);
bool rf_add(Index *,const unsigned short *,size_t,int);
const int *rf_candidates(const Index *,const unsigned short *,size_t,size_t *);
}
extern "C" bool rf_cover(const char *,uint32_t,void (*)(uintptr_t,const unsigned char *,size_t),uintptr_t);
