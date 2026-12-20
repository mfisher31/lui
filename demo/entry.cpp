// SPDX-FileCopyrightText: 2019 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/widgets/entry.hpp>
#include <lui/widgets/slider.hpp>
#include <lui/widgets/widget.hpp>

#include "demo.hpp"
#include "utils.hpp"

namespace lui::widgets {
using namespace lui::graphics;
namespace demo {

class EntryDemo : public DemoWidget {
public:
    EntryDemo() {
        add (entry);
        show_all();
        set_size (640, 360);
        entry.grab_focus();
        entry.repaint();
    }

    ~EntryDemo() {}

private:
    void update_text (Slider& slider) {
    }

    void resized() override {
        const auto w = bounds().at (0).width;
        entry.set_bounds (10, 10, w - 20, 30);
    }

private:
    Entry entry;
};

std::unique_ptr<Widget> create_entry_demo() {
    return std::make_unique<EntryDemo>();
}

} // namespace demo
} // namespace lui::widgets
