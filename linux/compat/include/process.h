// <process.h> of the Microsoft C runtime: threads (linux/winshim/crt.cpp).
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uintptr_t _beginthreadex(void* security, unsigned stackSize, unsigned (*start)(void*), void* argument, unsigned flags,
                         unsigned* threadId);
void _endthreadex(unsigned result);
#ifdef __cplusplus
}
#endif
