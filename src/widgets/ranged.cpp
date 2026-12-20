// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/widgets/ranged.hpp>

#include "detail/util.hpp"

namespace lui::widgets {
using namespace lui::graphics;
namespace detail {

class Ranged {
public:
    Ranged (lui::widgets::Ranged& o) : owner (o) {}

private:
    friend class lui::widgets::Ranged;
    lui::widgets::Ranged& owner;
    Range<double> range;
    double value = 0.0;
};

} // namespace detail

Ranged::Ranged() : impl (std::make_unique<detail::Ranged> (*this)) {}
Ranged::~Ranged() { impl.reset(); }

const Range<double>& Ranged::range() const noexcept { return impl->range; }
double Ranged::value() const noexcept { return impl->value; }

void Ranged::set_value (double value, Notify notify) {
    if (impl->value == value)
        return;

    impl->value = value;

    resized();
    repaint();

    if (notify == Notify::NONE)
        return;

    if (on_value_changed) {
        if (notify == Notify::SYNC)
            on_value_changed();
        else { /* trigger async callback somehow */
        }
    }
}

void Ranged::set_range (double min, double max) {
    if (min >= max)
        return;
    if (min != impl->range.min || max != impl->range.max) {
        impl->range.min = min;
        impl->range.max = max;
    }
}

} // namespace lui::widgets