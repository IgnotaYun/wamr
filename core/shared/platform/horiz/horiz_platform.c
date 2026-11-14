/*
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "platform_api_vmcore.h"
#include "platform_api_extension.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#ifdef __SWITCH2__
#include <kaihen.h>

static inline bool
horiz_jit_prepare_exec(Jit *jit)
{
    (void)jit;
    return true;
}

static inline bool
horiz_jit_flush_dcache(Jit *jit, size_t offset, void *rw, size_t size)
{
    return R_SUCCEEDED(kaihenPublishJitAlias(jit, offset, rw, size));
}
#else
static inline bool
horiz_jit_prepare_exec(Jit *jit)
{
    return R_SUCCEEDED(jitTransitionToExecutable(jit));
}

static inline bool
horiz_jit_flush_dcache(Jit *jit, size_t offset, void *rw, size_t size)
{
    (void)jit;
    (void)offset;
    armDCacheFlush(rw, size);
    return true;
}
#endif

/* AOT code retains RX addresses for relocations; writes use the paired RW
 * alias of a per-mapping <switch/kernel/jit.h> Jit object (CodeMemory dual-map
 * on Switch 1, kaiHEN persistent staging alias on Switch 2). Data mappings use
 * malloc memory with explicit WASM bounds checks. */
typedef struct Mapping {
    struct Mapping *next;
    void *base;
    void *rw;
    size_t size;
    Jit jit;
    bool executable;
    bool dirty;
} Mapping;

static Mapping *mappings;
static pthread_mutex_t mappings_lock = PTHREAD_MUTEX_INITIALIZER;

static Mapping *
find_mapping_with_offset(const void *address, size_t size, size_t *out_offset)
{
    uintptr_t value = (uintptr_t)address;
    Mapping *m;

    for (m = mappings; m; m = m->next) {
        uintptr_t base = (uintptr_t)m->base;
        if (value >= base && size <= m->size && value - base <= m->size - size) {
            if (out_offset)
                *out_offset = (size_t)(value - base);
            return m;
        }
        if (m->executable && m->rw) {
            uintptr_t rw = (uintptr_t)m->rw;
            if (value >= rw && size <= m->size && value - rw <= m->size - size) {
                if (out_offset)
                    *out_offset = (size_t)(value - rw);
                return m;
            }
        }
    }
    return NULL;
}

static Mapping *
find_mapping(const void *address, size_t size)
{
    return find_mapping_with_offset(address, size, NULL);
}

int
bh_platform_init(void)
{
    return 0;
}

void
bh_platform_destroy(void)
{
    assert(mappings == NULL);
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
os_dumps_proc_mem_info(char *out, unsigned int size)
{
    (void)out;
    (void)size;
    return -1;
}

int
os_vprintf(const char *fmt, va_list ap)
{
#ifndef BH_VPRINTF
    return vprintf(fmt, ap);
#else
    return BH_VPRINTF(fmt, ap);
#endif
}

int
os_printf(const char *fmt, ...)
{
    int ret = 0;
    va_list ap;

    va_start(ap, fmt);
#ifndef BH_VPRINTF
    ret += vprintf(fmt, ap);
#else
    ret += BH_VPRINTF(fmt, ap);
#endif
    va_end(ap);

    return ret;
}

uint64
os_time_get_boot_us(void)
{
    uint64 ticks = armGetSystemTick();
    uint64 freq = armGetSystemTickFreq();

    return ticks / freq * 1000000 + ticks % freq * 1000000 / freq;
}

uint64
os_time_thread_cputime_us(void)
{
    /* Query this thread's executed ticks via InfoType_ThreadTickCount. */
    Thread *self = threadGetSelf();
    u64 ticks = 0;
    uint64 freq;

    if (!self
        || R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, self->handle,
                               UINT64_MAX)))
        return 0;

    freq = armGetSystemTickFreq();
    return ticks / freq * 1000000 + ticks % freq * 1000000 / freq;
}

korp_tid
os_self_thread(void)
{
    return pthread_self();
}

uint8 *
os_thread_get_stack_boundary(void)
{
    Thread *self = threadGetSelf();
    return self ? (uint8 *)self->stack_mirror : NULL;
}

void
os_thread_jit_write_protect_np(bool enabled)
{
    /* RW/RX are separate mappings. */
    (void)enabled;
}

int
os_thread_env_init(void)
{
    return 0;
}

void
os_thread_env_destroy(void)
{
}

bool
os_thread_env_inited(void)
{
    return true;
}

typedef struct {
    thread_start_routine_t start;
    void *arg;
} horiz_thread_start_arg;

static void *
horiz_thread_start(void *p)
{
    horiz_thread_start_arg a = *(horiz_thread_start_arg *)p;

    BH_FREE(p);
    return a.start(a.arg);
}

int
os_thread_create_with_prio(korp_tid *tid, thread_start_routine_t start,
                           void *arg, unsigned int stack_size, int prio)
{
    pthread_attr_t attr;
    horiz_thread_start_arg *s;
    int rc;

    (void)prio;
    if (!tid || !start)
        return BHT_ERROR;

    s = BH_MALLOC(sizeof(*s));
    if (!s)
        return BHT_ERROR;

    s->start = start;
    s->arg = arg;
    if (pthread_attr_init(&attr) != 0) {
        BH_FREE(s);
        return BHT_ERROR;
    }
    if (stack_size > 0)
        pthread_attr_setstacksize(&attr, stack_size);

    rc = pthread_create(tid, &attr, horiz_thread_start, s);
    pthread_attr_destroy(&attr);
    if (rc != 0)
        BH_FREE(s);

    return rc == 0 ? BHT_OK : BHT_ERROR;
}

int
os_thread_create(korp_tid *tid, thread_start_routine_t start, void *arg,
                 unsigned int stack_size)
{
    return os_thread_create_with_prio(tid, start, arg, stack_size,
                                      BH_THREAD_DEFAULT_PRIORITY);
}

int
os_thread_join(korp_tid thread, void **retval)
{
    return pthread_join(thread, retval) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_thread_detach(korp_tid thread)
{
    return pthread_detach(thread) == 0 ? BHT_OK : BHT_ERROR;
}

void
os_thread_exit(void *retval)
{
    pthread_exit(retval);
}

int
os_usleep(uint32 usec)
{
    svcSleepThread((int64_t)usec * 1000);
    return 0;
}

int
os_mutex_init(korp_mutex *m)
{
    return pthread_mutex_init(m, NULL) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_mutex_destroy(korp_mutex *m)
{
    return pthread_mutex_destroy(m) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_mutex_lock(korp_mutex *m)
{
    return pthread_mutex_lock(m) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_mutex_unlock(korp_mutex *m)
{
    return pthread_mutex_unlock(m) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_recursive_mutex_init(korp_mutex *m)
{
    pthread_mutexattr_t attr;
    int result = pthread_mutexattr_init(&attr);

    if (result)
        return BHT_ERROR;

    result = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    if (!result)
        result = pthread_mutex_init(m, &attr);
    pthread_mutexattr_destroy(&attr);
    return result == 0 ? BHT_OK : BHT_ERROR;
}

int
os_cond_init(korp_cond *c)
{
    return pthread_cond_init(c, NULL) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_cond_destroy(korp_cond *c)
{
    return pthread_cond_destroy(c) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_cond_wait(korp_cond *c, korp_mutex *m)
{
    return pthread_cond_wait(c, m) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_cond_signal(korp_cond *c)
{
    return pthread_cond_signal(c) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_cond_broadcast(korp_cond *c)
{
    return pthread_cond_broadcast(c) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_cond_reltimedwait(korp_cond *c, korp_mutex *m, uint64 usec)
{
    struct timespec deadline;
    int result;

    if (usec == UINT64_MAX)
        return os_cond_wait(c, m);

    if (clock_gettime(CLOCK_REALTIME, &deadline))
        return BHT_ERROR;

    deadline.tv_sec += usec / 1000000;
    deadline.tv_nsec += (usec % 1000000) * 1000;
    if (deadline.tv_nsec >= 1000000000) {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000;
    }
    result = pthread_cond_timedwait(c, m, &deadline);
    if (result == 0)
        return BHT_OK;
    return result == ETIMEDOUT ? BHT_TIMED_OUT : BHT_ERROR;
}

int
os_rwlock_init(korp_rwlock *l)
{
    return pthread_rwlock_init(l, NULL) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_rwlock_rdlock(korp_rwlock *l)
{
    return pthread_rwlock_rdlock(l) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_rwlock_wrlock(korp_rwlock *l)
{
    return pthread_rwlock_wrlock(l) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_rwlock_unlock(korp_rwlock *l)
{
    return pthread_rwlock_unlock(l) == 0 ? BHT_OK : BHT_ERROR;
}

int
os_rwlock_destroy(korp_rwlock *l)
{
    return pthread_rwlock_destroy(l) == 0 ? BHT_OK : BHT_ERROR;
}

void *
os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file)
{
    Mapping *m;

    (void)hint;
    if (!size || size > SIZE_MAX - 4095 || flags != MMAP_MAP_NONE || file != -1)
        return NULL;

    size = (size + 4095) & ~(size_t)4095;
    m = calloc(1, sizeof(*m));
    if (!m)
        return NULL;

    m->size = size;
    m->executable = (prot & MMAP_PROT_EXEC) != 0;
    if (m->executable) {
        if (R_FAILED(jitCreate(&m->jit, size))) {
            free(m);
            return NULL;
        }
        m->base = jitGetRxAddr(&m->jit);
        m->rw = jitGetRwAddr(&m->jit);
        /* Require concurrent RW+RX dual mapping (CodeMemory on Switch 1, or
         * kaiHEN persistent staging alias via -lkaihen on Switch 2). */
        if (!m->base || !m->rw || m->rw == m->jit.src_addr) {
            jitClose(&m->jit);
            free(m);
            return NULL;
        }
        memset(m->rw, 0, size);
        if (!horiz_jit_prepare_exec(&m->jit)) {
            jitClose(&m->jit);
            free(m);
            return NULL;
        }
        m->dirty = true;
    }
    else {
        m->base = malloc(size);
        if (!m->base) {
            free(m);
            return NULL;
        }
        memset(m->base, 0, size);
    }

    pthread_mutex_lock(&mappings_lock);
    m->next = mappings;
    mappings = m;
    pthread_mutex_unlock(&mappings_lock);
    return m->base;
}

#if (WASM_MEM_DUAL_BUS_MIRROR != 0)
static void *
os_get_writable_alias(void *address, size_t size)
{
    Mapping *m;
    size_t offset = 0;
    void *result = NULL;

    if (!size)
        return NULL;

    pthread_mutex_lock(&mappings_lock);
    m = find_mapping_with_offset(address, size, &offset);
    if (m) {
        if (m->executable) {
            m->dirty = true;
            result = (uint8_t *)m->rw + offset;
        }
        else {
            result = address;
        }
    }
    pthread_mutex_unlock(&mappings_lock);
    return result;
}

void *
os_get_dbus_mirror(void *address)
{
    void *result = os_get_writable_alias(address, 1);
    return result ? result : address;
}
#endif

void
os_munmap(void *address, size_t size)
{
    Mapping **link;
    Mapping *m;

    if (!address)
        return;

    pthread_mutex_lock(&mappings_lock);
    link = &mappings;
    while (*link && (*link)->base != address)
        link = &(*link)->next;
    m = *link;
    if (!m || size > m->size) {
        pthread_mutex_unlock(&mappings_lock);
        abort();
    }
    *link = m->next;
    pthread_mutex_unlock(&mappings_lock);

    if (m->executable)
        (void)jitClose(&m->jit);
    else
        free(m->base);
    free(m);
}

int
os_mprotect(void *address, size_t size, int prot)
{
    Mapping *m;
    int result;

    pthread_mutex_lock(&mappings_lock);
    m = find_mapping(address, size);
    /* Code memory stays split across permanent RX and RW aliases, never RWX:
     * accept write/exec transitions on executable mappings because callers
     * write through os_get_dbus_mirror(), but refuse promoting data memory
     * to executable (WAMR must request MMAP_PROT_EXEC at os_mmap time). */
    result = !m || ((prot & MMAP_PROT_EXEC) && !m->executable) ? -1 : 0;
    pthread_mutex_unlock(&mappings_lock);
    return result;
}

void *
os_mremap(void *old, size_t old_size, size_t new_size)
{
    Mapping *m;
    void *base;

    if (!old_size || !new_size || new_size > SIZE_MAX - 4095)
        return NULL;

    new_size = (new_size + 4095) & ~(size_t)4095;
    pthread_mutex_lock(&mappings_lock);
    m = find_mapping(old, old_size);
    if (!m || m->executable || m->base != old) {
        pthread_mutex_unlock(&mappings_lock);
        return NULL;
    }
    /* Grow via realloc() so adjacent free space in the process newlib heap can
     * be reused without holding two full copies; on failure m->base stays valid. */
    base = realloc(m->base, new_size);
    if (!base) {
        pthread_mutex_unlock(&mappings_lock);
        return NULL;
    }
    if (new_size > m->size)
        memset((uint8_t *)base + m->size, 0, new_size - m->size);
    m->base = base;
    m->size = new_size;
    pthread_mutex_unlock(&mappings_lock);
    return base;
}

void
os_dcache_flush(void)
{
    Mapping *m;

    pthread_mutex_lock(&mappings_lock);
    for (m = mappings; m; m = m->next) {
        if (m->executable && m->dirty) {
            if (!horiz_jit_flush_dcache(&m->jit, 0, m->rw, m->size)) {
                pthread_mutex_unlock(&mappings_lock);
                abort();
            }
            m->dirty = false;
        }
    }
    pthread_mutex_unlock(&mappings_lock);
}

void
os_icache_flush(void *address, size_t size)
{
    Mapping *m;
    size_t offset = 0;
    uint8_t *rw;
    uint8_t *rx;

    if (!size)
        return;

    pthread_mutex_lock(&mappings_lock);
    m = find_mapping_with_offset(address, size, &offset);
    if (!m || !m->executable) {
        pthread_mutex_unlock(&mappings_lock);
        abort();
    }
    rw = (uint8_t *)m->rw + offset;
    rx = (uint8_t *)m->base + offset;
    if (!horiz_jit_flush_dcache(&m->jit, offset, rw, size)) {
        pthread_mutex_unlock(&mappings_lock);
        abort();
    }
    armICacheInvalidate(rx, size);
    if (offset == 0 && size >= m->size)
        m->dirty = false;
    pthread_mutex_unlock(&mappings_lock);
}
