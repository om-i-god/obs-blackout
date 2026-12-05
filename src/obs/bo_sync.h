/* Blackout — a mutex and an atomic long without libobs' util/threading.h, whose Windows build needs
 * OBS's w32-pthreads headers and import library. SRWLOCK / Interlocked* on Windows, pthreads and
 * compiler atomics elsewhere. The lock is not recursive. */
#pragma once

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef SRWLOCK bo_lock;
static inline void bo_lock_init(bo_lock *l) { InitializeSRWLock(l); }
static inline void bo_lock_free(bo_lock *l) { (void)l; }
static inline void bo_lock_take(bo_lock *l) { AcquireSRWLockExclusive(l); }
static inline void bo_lock_give(bo_lock *l) { ReleaseSRWLockExclusive(l); }
static inline long bo_atomic_load(volatile long *p) { return InterlockedCompareExchange(p, 0, 0); }
static inline void bo_atomic_store(volatile long *p, long v) { InterlockedExchange(p, v); }
#else
#include <pthread.h>
typedef pthread_mutex_t bo_lock;
static inline void bo_lock_init(bo_lock *l) { pthread_mutex_init(l, NULL); }
static inline void bo_lock_free(bo_lock *l) { pthread_mutex_destroy(l); }
static inline void bo_lock_take(bo_lock *l) { pthread_mutex_lock(l); }
static inline void bo_lock_give(bo_lock *l) { pthread_mutex_unlock(l); }
static inline long bo_atomic_load(volatile long *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static inline void bo_atomic_store(volatile long *p, long v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
#endif
