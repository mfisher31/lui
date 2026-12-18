#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <utility>

/** Where an interpreter's memory comes from. Every block is aligned to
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

/** Takes blocks from std::aligned_alloc. It holds no data, so one object
    serves every interpreter. */
class SystemAllocator final : public Allocator {
public:
    void* allocate (std::size_t size) override {
        // aligned_alloc needs a size that's a multiple of the alignment
        const std::size_t rounded = (std::max<std::size_t> (size, 1) + alignment - 1) & ~(alignment - 1);
        if (void* block = std::aligned_alloc (alignment, rounded))
            return block;
        throw std::bad_alloc();
    }

    void free (void* block, std::size_t) noexcept override { std::free (block); }
};

/** The allocator used when none is given. */
inline Allocator& default_allocator() noexcept {
    static SystemAllocator allocator;
    return allocator;
}

/** The header of every object the garbage collector manages: tables,
    closures and cells. Strings are managed by their StringTable instead.

    `marked` is set while collecting, for each object that can be reached.
    A `fixed` object is never collected: it isn't in any heap, such as the
    closure a function's syntax tree holds for when it captures nothing. */
struct GcObject {
    enum Kind : uint8_t {
        table,
        closure,
        cell
    };

    explicit GcObject (Kind k, bool is_fixed = false) noexcept
        : kind (k), fixed (is_fixed) {}

    GcObject* next { nullptr }; // the next object in its heap
    Kind kind;
    mutable bool marked { false }; // set while collecting, on objects that can still be reached
    bool fixed { false };
};

/** All the memory of one interpreter.

    Every allocation an interpreter makes while running a script comes from
    its heap: objects, table storage, strings and the string table's index.
    Some memory is still taken from the C++ runtime, but never while a script
    runs: the value stack, made once with the interpreter; the collector's
    list of objects to visit, which keeps its capacity between collections;
    and everything the parser makes.

    The heap keeps a list of its objects, which the collector walks to free
    the ones it didn't mark, and counts the bytes in use, which decides when
    a collection is due. */
class Heap {
public:
    /** The fewest bytes in use that make a collection due. */
    static constexpr std::size_t minimum_threshold = 256 * 1024;

    explicit Heap (Allocator& allocator = default_allocator()) noexcept
        : _allocator (allocator) {}

    /** Frees every object that's still in the heap. */
    ~Heap();

    Heap (const Heap&)            = delete;
    Heap& operator= (const Heap&) = delete;

    void* allocate (std::size_t size) {
        void* block = _allocator.allocate (size);
        _in_use += size;
        return block;
    }

    void free (void* block, std::size_t size) noexcept {
        _allocator.free (block, size);
        _in_use -= size;
    }

    /** Makes an object of type T, a GcObject, and adds it to the heap. */
    template <class T, class... Args>
    T* make (Args&&... args) {
        void* block = allocate (sizeof (T));
        T* object;
        try {
            object = new (block) T (std::forward<Args> (args)...);
        } catch (...) {
            free (block, sizeof (T));
            throw;
        }
        add (object);
        return object;
    }

    /** Adds an object made in memory from allocate(), so the collector can free it. */
    void add (GcObject* object) noexcept {
        object->next = std::exchange (_objects, object);
    }

    /** Frees every object that isn't marked, and clears the marks of the rest. */
    void sweep() noexcept;

    /** Sets when the next collection is due, from the bytes in use after one:
        when the memory in use has doubled. */
    void reset_threshold() noexcept {
        _threshold = std::max (_in_use * 2, minimum_threshold);
    }

    /** True once enough memory is in use that a collection is due. */
    bool collection_due() const noexcept { return _in_use >= _threshold; }

    /** Bytes allocated and not yet freed. */
    std::size_t in_use() const noexcept { return _in_use; }

private:
    Allocator& _allocator;
    GcObject* _objects { nullptr };
    std::size_t _in_use { 0 };
    std::size_t _threshold { minimum_threshold };

    void destroy (GcObject* object) noexcept;
};

/** A standard library allocator that takes memory from a Heap, so containers
    inside tables and the interpreter count toward it and use its Allocator. */
template <class T>
class HeapAllocator {
public:
    using value_type = T;

    explicit HeapAllocator (Heap& heap) noexcept
        : _heap (&heap) {}

    template <class U>
    HeapAllocator (const HeapAllocator<U>& other) noexcept
        : _heap (&other.heap()) {}

    T* allocate (std::size_t n) {
        static_assert (alignof (T) <= Allocator::alignment);
        return static_cast<T*> (_heap->allocate (n * sizeof (T)));
    }

    void deallocate (T* block, std::size_t n) noexcept {
        _heap->free (block, n * sizeof (T));
    }

    Heap& heap() const noexcept { return *_heap; }

    template <class U>
    bool operator== (const HeapAllocator<U>& other) const noexcept { return _heap == &other.heap(); }

private:
    Heap* _heap;
};
