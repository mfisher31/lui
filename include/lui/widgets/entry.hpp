// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/widget.hpp>

// clang-format off
namespace lui::widgets::detail { class Entry; }
// clang-format on

namespace lui::widgets {
using namespace lui::graphics;

/** Single line text entry widget 
    @ingroup widgets
    @headerfile lui/widgets/entry.hpp
*/
class LUI_WIDGETS_API Entry : public Widget {
public:
    Entry();
    virtual ~Entry();

private:
    friend class detail::Entry;
    std::unique_ptr<detail::Entry> impl;

    /** @private */
    bool obstructed (int x, int y) override;
    /** @private */
    bool key_down (const KeyEvent& ev) override;
    /** @private */
    bool text_entry (const TextEvent& ev) override;
    /** @private */
    void paint (Graphics& g) override;
    /** @private */
    void pressed (const Event& ev) override;
};

} // namespace lui::widgets
