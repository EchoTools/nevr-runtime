// The prelude bulkworker force-includes when it compiles a model attempt
// (bulk.GhidraPrelude). Sources promoted from pipeline runs include it first,
// so they compile exactly as they were proven.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdarg>
#include <new>
typedef unsigned char undefined; typedef unsigned char undefined1; typedef unsigned short undefined2;
typedef unsigned int undefined4; typedef unsigned long long undefined8;
typedef unsigned int uint; typedef std::uint64_t ulong; typedef unsigned short ushort; typedef unsigned char uchar;
typedef unsigned char byte; typedef unsigned short word; typedef unsigned int dword; typedef unsigned long long qword;
typedef long long longlong; typedef unsigned long long ulonglong;
typedef unsigned char uint1; typedef unsigned short uint2; typedef unsigned int uint4; typedef unsigned long long uint8;
typedef signed char int1; typedef short int2; typedef int int4; typedef long long int8;
typedef void (*code)(void);
#ifndef NEVR_PRELUDE_SPINLOCK
#define NEVR_PRELUDE_SPINLOCK
template <class T> struct NevrUnqual { typedef T type; };
template <class T> struct NevrUnqual<volatile T> { typedef T type; };
// Spin until the lock word is 0, then take it (0 -> 1).
template <class T> static inline void NevrSpinLock(T *lock) {
  for (;;) {
    while (__atomic_load_n(lock, __ATOMIC_ACQUIRE) != 0) {
    }
    typename NevrUnqual<T>::type expected = 0;
    if (__atomic_compare_exchange_n(lock, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
      return;
    }
  }
}
// Release the lock word (store 0).
template <class T> static inline void NevrSpinUnlock(T *lock) { __atomic_store_n(lock, 0, __ATOMIC_RELEASE); }
#endif
