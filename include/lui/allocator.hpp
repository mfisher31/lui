// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>

namespace lui {

/** Where a state's memory comes from. Every block is aligned to
    Allocator::alignment, and is freed with the size it was allocated with.

    The default takes blocks from the C library. A host with realtime threads
    can supply one that hands out blocks from memory reserved ahead of time. */
class Allocator {
public:
    static constexpr std::size_t alignment = 16;

    virtual ~Allocator() = default;

    /** A block of at least `size` bytes. Throws std::bad_alloc if there's no memory. */
    virtual void* allocate (std::size_t size) = 0;

    /** Frees a block that allocate() returned for the same `size`. */
    virtual void free (void* block, std::size_t size) noexcept = 0;
};

} // namespace lui
