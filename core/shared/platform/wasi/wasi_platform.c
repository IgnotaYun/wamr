/*
 * Copyright (C) 2019 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "platform_api_vmcore.h"
#include "platform_api_extension.h"

static bool g_thread_env_inited = false;

int
bh_platform_init(void)
{
    g_thread_env_inited = true;
    return 0;
}

void
bh_platform_destroy(void)
{
    g_thread_env_inited = false;
}

void *
os_malloc(unsigned size)
{
    return malloc(size);
}

void *
os_realloc(void *ptr, unsigned size)
{
    return realloc(ptr, size);
}

void
os_free(void *ptr)
{
    free(ptr);
}

int
os_printf(const char *format, ...)
{
    int ret;
    va_list ap;

    va_start(ap, format);
    ret = vprintf(format, ap);
    va_end(ap);
    fflush(stdout);
    return ret;
}

int
os_vprintf(const char *format, va_list ap)
{
    int ret = vprintf(format, ap);
    fflush(stdout);
    return ret;
}

uint64
os_time_get_boot_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return ((uint64)ts.tv_sec * 1000000ULL) + ((uint64)ts.tv_nsec / 1000ULL);
}

uint64
os_time_thread_cputime_us(void)
{
    return os_time_get_boot_us();
}

korp_tid
os_self_thread(void)
{
    return (korp_tid)1;
}

uint8 *
os_thread_get_stack_boundary(void)
{
    return NULL;
}

void
os_thread_jit_write_protect_np(bool enabled)
{
    (void)enabled;
}

int
os_mutex_init(korp_mutex *mutex)
{
    if (mutex)
        *mutex = 0;
    return BHT_OK;
}

int
os_recursive_mutex_init(korp_mutex *mutex)
{
    if (mutex)
        *mutex = 0;
    return BHT_OK;
}

int
os_mutex_destroy(korp_mutex *mutex)
{
    (void)mutex;
    return BHT_OK;
}

int
os_mutex_lock(korp_mutex *mutex)
{
    (void)mutex;
    return BHT_OK;
}

int
os_mutex_unlock(korp_mutex *mutex)
{
    (void)mutex;
    return BHT_OK;
}

int
os_cond_init(korp_cond *cond)
{
    if (cond)
        *cond = 0;
    return BHT_OK;
}

int
os_cond_destroy(korp_cond *cond)
{
    (void)cond;
    return BHT_OK;
}

int
os_cond_wait(korp_cond *cond, korp_mutex *mutex)
{
    (void)cond;
    (void)mutex;
    return BHT_OK;
}

int
os_cond_reltimedwait(korp_cond *cond, korp_mutex *mutex, uint64 useconds)
{
    (void)cond;
    (void)mutex;
    (void)useconds;
    return BHT_OK;
}

int
os_cond_signal(korp_cond *cond)
{
    (void)cond;
    return BHT_OK;
}

int
os_cond_broadcast(korp_cond *cond)
{
    (void)cond;
    return BHT_OK;
}

int
os_rwlock_init(korp_rwlock *lock)
{
    if (lock)
        *lock = 0;
    return BHT_OK;
}

int
os_rwlock_rdlock(korp_rwlock *lock)
{
    (void)lock;
    return BHT_OK;
}

int
os_rwlock_wrlock(korp_rwlock *lock)
{
    (void)lock;
    return BHT_OK;
}

int
os_rwlock_unlock(korp_rwlock *lock)
{
    (void)lock;
    return BHT_OK;
}

int
os_rwlock_destroy(korp_rwlock *lock)
{
    (void)lock;
    return BHT_OK;
}

korp_sem *
os_sem_open(const char *name, int oflags, int mode, int val)
{
    (void)name;
    (void)oflags;
    (void)mode;
    (void)val;
    return NULL;
}

int
os_sem_close(korp_sem *sem)
{
    (void)sem;
    return BHT_ERROR;
}

int
os_sem_wait(korp_sem *sem)
{
    (void)sem;
    return BHT_ERROR;
}

int
os_sem_trywait(korp_sem *sem)
{
    (void)sem;
    return BHT_ERROR;
}

int
os_sem_post(korp_sem *sem)
{
    (void)sem;
    return BHT_ERROR;
}

int
os_sem_getvalue(korp_sem *sem, int *sval)
{
    (void)sem;
    (void)sval;
    return BHT_ERROR;
}

int
os_sem_unlink(const char *name)
{
    (void)name;
    return BHT_ERROR;
}

int
os_thread_env_init(void)
{
    g_thread_env_inited = true;
    return BHT_OK;
}

void
os_thread_env_destroy(void)
{
    g_thread_env_inited = false;
}

bool
os_thread_env_inited(void)
{
    return g_thread_env_inited;
}

int
os_thread_create(korp_tid *p_tid, thread_start_routine_t start, void *arg,
                 unsigned int stack_size)
{
    (void)p_tid;
    (void)start;
    (void)arg;
    (void)stack_size;
    return BHT_ERROR;
}

int
os_thread_create_with_prio(korp_tid *p_tid, thread_start_routine_t start,
                           void *arg, unsigned int stack_size, int prio)
{
    (void)p_tid;
    (void)start;
    (void)arg;
    (void)stack_size;
    (void)prio;
    return BHT_ERROR;
}

int
os_thread_join(korp_tid thread, void **retval)
{
    (void)thread;
    (void)retval;
    return BHT_ERROR;
}

int
os_thread_detach(korp_tid thread)
{
    (void)thread;
    return BHT_ERROR;
}

void
os_thread_exit(void *retval)
{
    (void)retval;
}

int
os_usleep(uint32 usec)
{
    struct timespec ts;
    ts.tv_sec = usec / 1000000U;
    ts.tv_nsec = (long)(usec % 1000000U) * 1000L;
    nanosleep(&ts, NULL);
    return BHT_OK;
}

int
os_blocking_op_init(void)
{
    return BHT_OK;
}

void
os_begin_blocking_op(void)
{}

void
os_end_blocking_op(void)
{}

int
os_wakeup_blocking_op(korp_tid tid)
{
    (void)tid;
    return BHT_OK;
}

void *
os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file)
{
    void *ptr = NULL;
    (void)hint;
    (void)flags;

    if ((prot & MMAP_PROT_EXEC) != 0 || file != os_get_invalid_handle())
        return NULL;
    if (size == 0)
        return NULL;
    if (posix_memalign(&ptr, 65536, size) != 0)
        return NULL;
    memset(ptr, 0, size);
    return ptr;
}

void
os_munmap(void *addr, size_t size)
{
    (void)size;
    free(addr);
}

int
os_mprotect(void *addr, size_t size, int prot)
{
    (void)addr;
    (void)size;
    if ((prot & MMAP_PROT_EXEC) != 0)
        return BHT_ERROR;
    return BHT_OK;
}

void
os_dcache_flush(void)
{}

void
os_icache_flush(void *start, size_t len)
{
    (void)start;
    (void)len;
}
