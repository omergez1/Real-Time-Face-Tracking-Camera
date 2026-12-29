// A mutex with priority inheritance (D-046).
//
// Why: the Control thread runs with SCHED_FIFO (real-time), Vision with normal priority,
// and both use the same slot. If Vision holds the lock and gets preempted, Control would
// wait for a low-priority thread (priority inversion). With PTHREAD_PRIO_INHERIT the kernel
// lifts the holder to the waiter's priority until it unlocks, so Control waits at most the
// length of the short critical section.
//
// std::mutex can't do this (it is portable and has no protocol setting), so this class
// wraps the C API (pthread_mutex_*) in RAII style: init in the constructor, destroy in the
// destructor. It has lock()/unlock()/try_lock(), so std::lock_guard, std::unique_lock and
// std::condition_variable_any accept it like any other mutex.
#pragma once

#include <pthread.h>

#include <system_error>

class PiMutex {
public:
    PiMutex() {
        pthread_mutexattr_t attr;
        throwIfError(pthread_mutexattr_init(&attr), "pthread_mutexattr_init");

        int err = pthread_mutexattr_setprotocol(&attr, PTHREAD_PRIO_INHERIT);
        if (err == 0) {
            err = pthread_mutex_init(&mutex_, &attr);
        }
        pthread_mutexattr_destroy(&attr);  // the mutex keeps its own copy of the settings
        throwIfError(err, "pthread_mutex_init with PTHREAD_PRIO_INHERIT");
    }

    ~PiMutex() { pthread_mutex_destroy(&mutex_); }

    // A mutex is one object in memory that threads agree on: copying it makes no sense.
    PiMutex(const PiMutex&) = delete;
    PiMutex& operator=(const PiMutex&) = delete;

    void lock() { throwIfError(pthread_mutex_lock(&mutex_), "pthread_mutex_lock"); }
    void unlock() { pthread_mutex_unlock(&mutex_); }
    bool try_lock() { return pthread_mutex_trylock(&mutex_) == 0; }

private:
    // pthread functions return the error number (they don't set errno, unlike most of libc).
    static void throwIfError(int err, const char* what) {
        if (err != 0) {
            throw std::system_error(err, std::generic_category(), what);
        }
    }

    pthread_mutex_t mutex_;
};
