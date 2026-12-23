// Force-included only for the desktop cellSaveData translation unit.
#pragma once
#include <stdio.h>
size_t buzz_profile_read(void *,size_t,size_t,FILE *);
size_t buzz_profile_write(const void *,size_t,size_t,FILE *);
#define fread buzz_profile_read
#define fwrite buzz_profile_write
