// Compatibility shim for desktop code running on the Vita game thread.
// Guarded pthread spawners fall back to synchronous work. The presenter,
// vertex worker and audio outputs use native kernel threads and can run
// concurrently with the game. Use kernel synchronization or C++ atomics
// for shared state. This shim provides neither mutual exclusion nor
// distinct pthread identities or thread-local keys for kernel threads.
#include <pthread.h>
#include <string.h>

extern "C"
{
    // ---- thread creation: honest failure, caught by the guarded spawners ----
    int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                       void *(*start_routine)(void *), void *arg)
    {
        (void)thread;
        (void)attr;
        (void)start_routine;
        (void)arg;
        return EPERM;
    }
    int pthread_join(pthread_t thread, void **value_ptr)
    {
        (void)thread;
        if (value_ptr)
            *value_ptr = nullptr;
        return 0;
    }
    pthread_t pthread_self(void)
    {
        pthread_t self;
        memset(&self, 0, sizeof self);
        return self;
    }
    int pthread_equal(pthread_t a, pthread_t b)
    {
        return memcmp(&a, &b, sizeof a) == 0;
    }
    int pthread_detach(pthread_t) { return 0; }
    void pthread_exit(void *) {}

    // ---- mutexes: game-thread-only compatibility ----
    int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *)
    {
        memset(mutex, 0, sizeof *mutex);
        return 0;
    }
    int pthread_mutex_destroy(pthread_mutex_t *) { return 0; }
    int pthread_mutex_lock(pthread_mutex_t *) { return 0; }
    int pthread_mutex_trylock(pthread_mutex_t *) { return 0; }
    int pthread_mutex_unlock(pthread_mutex_t *) { return 0; }
    int pthread_mutexattr_init(pthread_mutexattr_t *) { return 0; }
    int pthread_mutexattr_destroy(pthread_mutexattr_t *) { return 0; }
    int pthread_mutexattr_settype(pthread_mutexattr_t *, int) { return 0; }

    // ---- condition variables: wait returns immediately (nothing signals) ----
    int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *)
    {
        memset(cond, 0, sizeof *cond);
        return 0;
    }
    int pthread_cond_destroy(pthread_cond_t *) { return 0; }
    int pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *) { return 0; }
    int pthread_cond_timedwait(pthread_cond_t *, pthread_mutex_t *, const struct timespec *)
    {
        return 0;
    }
    int pthread_cond_signal(pthread_cond_t *) { return 0; }
    int pthread_cond_broadcast(pthread_cond_t *) { return 0; }
    int pthread_condattr_init(pthread_condattr_t *) { return 0; }
    int pthread_condattr_destroy(pthread_condattr_t *) { return 0; }

    // ---- once: run the function the first time per once-control ----
    // (libstdc++ futures/call_once route through pthread_once; the newlib
    // stub returns -1 which surfaces as system_error('Unknown error').)
    int pthread_once(pthread_once_t *once_control, void (*init_routine)(void))
    {
        static pthread_once_t *seen[512];
        static unsigned seen_count = 0;
        for (unsigned i = 0; i < seen_count; ++i)
        {
            if (seen[i] == once_control)
                return 0; // already ran
        }
        if (seen_count < 512)
        {
            seen[seen_count++] = once_control;
            init_routine();
        }
        return 0;
    }

    // ---- thread-local keys: a tiny fixed slot table ----
    // pthread_key_t is a pointer type (PTE): slots are addressed by a small
    // index encoded directly into the key pointer.
    constexpr unsigned key_slots = 32;
    static const void *key_values[key_slots];
    static bool key_used[key_slots];
    int pthread_key_create(pthread_key_t *key, void (*destructor)(void *))
    {
        (void)destructor;
        for (unsigned slot = 0; slot < key_slots; ++slot)
        {
            if (!key_used[slot])
            {
                key_used[slot] = true;
                *key = reinterpret_cast<pthread_key_t>(slot + 1); // slot index + 1 (never null)
                return 0;
            }
        }
        return EAGAIN;
    }
    int pthread_key_delete(pthread_key_t key)
    {
        const uintptr_t slot = reinterpret_cast<uintptr_t>(key);
        if (slot >= 1 && slot <= key_slots)
        {
            key_used[slot - 1] = false;
            key_values[slot - 1] = nullptr;
        }
        return 0;
    }
    void *pthread_getspecific(pthread_key_t key)
    {
        const uintptr_t slot = reinterpret_cast<uintptr_t>(key);
        return slot >= 1 && slot <= key_slots ? const_cast<void *>(key_values[slot - 1]) : nullptr;
    }
    int pthread_setspecific(pthread_key_t key, const void *value)
    {
        const uintptr_t slot = reinterpret_cast<uintptr_t>(key);
        if (slot < 1 || slot > key_slots)
            return EINVAL;
        key_values[slot - 1] = value;
        return 0;
    }
}
