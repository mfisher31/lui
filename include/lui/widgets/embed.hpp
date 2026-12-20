// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/widget.hpp>

namespace lui::widgets {
using namespace lui::graphics;
namespace detail {
/** @private */
class Embed;
} // namespace detail

/** Embed native views in another Widget. 
    @ingroup widgets
    @headerfile lui/widgets/embed.hpp
 */
class LUI_WIDGETS_API Embed final : public Widget {
public:
    /** Initialize an embeddable widget */
    Embed();
    ~Embed();

    /** Returns the view of the embedded object
        @returns the host view of the proxy.
     */
    ViewRef proxy_view() const noexcept;

protected:
    /** @internal */
    void paint (Graphics& g) override;
    /** @internal */
    void resized() override;
    /** @internal */
    void children_changed() override;
    /** @internal */
    void parent_structure_changed() override;

private:
    std::unique_ptr<detail::Embed> impl;
    Embed (const Embed&)            = delete;
    Embed& operator= (const Embed&) = delete;
};

} // namespace lui::widgets
