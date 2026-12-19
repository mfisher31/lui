// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include "heap.hpp"

#include "closure.hpp"
#include "table.hpp"

namespace lui {

Heap::~Heap() {
    while (_objects != nullptr)
        destroy (std::exchange (_objects, _objects->next));
}

void Heap::sweep() noexcept {
    GcObject** link = &_objects;
    while (GcObject* object = *link) {
        if (object->marked) {
            object->marked = false;
            link           = &object->next;
        } else {
            *link = object->next;
            destroy (object);
        }
    }
}

// Runs the object's destructor and frees its memory. Doesn't touch anything
// it points to: a closure's function may already be gone.
void Heap::destroy (GcObject* object) noexcept {
    switch (object->kind) {
        case GcObject::table: {
            auto* table = static_cast<Table*> (object);
            table->~Table();
            free (table, sizeof (Table));
            break;
        }
        case GcObject::closure: {
            auto* closure = static_cast<Closure*> (object);
            free (closure, Closure::size_for (closure->count));
            break;
        }
        case GcObject::cell:
            free (static_cast<Cell*> (object), sizeof (Cell));
            break;
    }
}

} // namespace lui
