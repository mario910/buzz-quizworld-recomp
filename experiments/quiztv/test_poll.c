// Windows clang-cl /O2 /UNDEBUG test_poll.c
#include <windows.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t* vm_base;
static uint32_t ppu_vm_size;
static volatile uint32_t g_ppu_wake_ea[2] = {UINT32_MAX, UINT32_MAX};
static int s_wait_site_n, calls;
enum { object_ea = 0x709715e0, word_ea = 0x70971000 };

static BOOL check_wait(void* word, void* seen, size_t bytes, DWORD timeout) {
    assert(word == vm_base + word_ea && bytes == 4 && timeout == 1);
    assert(*(uint32_t*)seen == __builtin_bswap32(3u));
    assert(g_ppu_wake_ea[0] == word_ea || g_ppu_wake_ea[1] == word_ea);
    ++calls;
    SetLastError(ERROR_TIMEOUT);
    return FALSE;
}
#define WaitOnAddress check_wait
#include "poll.h"

static void retry(void) {
    for (int i=0; i<8; ++i) tv_poll_wait(object_ea);
}

int main(void) {
    _putenv_s("QUIZTV_PPU_WAIT","1");
    vm_base = VirtualAlloc(NULL,1ull<<32,MEM_RESERVE,PAGE_NOACCESS);
    assert(vm_base);
    uint32_t* word = VirtualAlloc(vm_base+word_ea,4096,MEM_COMMIT,PAGE_READWRITE);
    assert(word);
    uint32_t* field = (uint32_t*)(vm_base+object_ea+0x1c0);
    *field = __builtin_bswap32(word_ea);
    *word = __builtin_bswap32(3u);
    for (int i=0; i<7; ++i) tv_poll_wait(object_ea);
    assert(!calls);
    tv_poll_wait(object_ea);
    assert(calls==1 && g_ppu_wake_ea[0]==UINT32_MAX);
    g_ppu_wake_ea[0]=1;
    retry();
    assert(calls==2 && g_ppu_wake_ea[0]==1 && g_ppu_wake_ea[1]==UINT32_MAX);
    g_ppu_wake_ea[1]=2;
    retry();
    assert(g_ppu_wake_ea[1]==2);
    g_ppu_wake_ea[1]=UINT32_MAX;
    *word = __builtin_bswap32(4u);
    retry();
    *word = __builtin_bswap32(3u);
    s_wait_site_n=1;
    retry();
    s_wait_site_n=0;
    *field = __builtin_bswap32(word_ea+1);
    retry();
    ppu_vm_size=word_ea+4096;
    *field = __builtin_bswap32(ppu_vm_size);
    retry();
    for (int i=0; i<8; ++i) tv_poll_wait(UINT64_MAX-3);
    assert(calls==2 && g_ppu_wake_ea[1]==UINT32_MAX);
    VirtualFree(vm_base,0,MEM_RELEASE);
    puts("Quiz TV poll PASS");
}
