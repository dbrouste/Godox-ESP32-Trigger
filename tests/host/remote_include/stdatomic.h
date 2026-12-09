/* TinyCC does not implement C11 atomics. Use Win32 atomics in this host DLL. */
#pragma once
#include <windows.h>
typedef volatile LONG atomic_int;
#define atomic_load(p) InterlockedCompareExchange((p), 0, 0)
#define atomic_store(p, value) InterlockedExchange((p), (value))
