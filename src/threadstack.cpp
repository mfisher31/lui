// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include "threadstack.hpp"

#if defined(_WIN32)
#    define WIN32_LEAN_AND_MEAN
#    include <windows.h>
#elif defined(__APPLE__) || defined(__linux__)
#    include <pthread.h>
#endif

namespace lui {

const std::byte* thread_stack_end() noexcept {
#if defined(_WIN32)
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits (&low, &high);
    return reinterpret_cast<const std::byte*> (low);
#elif defined(__APPLE__)
    // Gives the stack's highest address
    const pthread_t self = pthread_self();
    return static_cast<const std::byte*> (pthread_get_stackaddr_np (self)) - pthread_get_stacksize_np (self);
#elif defined(__linux__)
    pthread_attr_t attr;
    if (pthread_getattr_np (pthread_self(), &attr) != 0)
        return nullptr;
    void* low        = nullptr;
    std::size_t size = 0;
    pthread_attr_getstack (&attr, &low, &size);
    pthread_attr_destroy (&attr);
    return static_cast<const std::byte*> (low);
#else
    return nullptr;
#endif
}

} // namespace lui
