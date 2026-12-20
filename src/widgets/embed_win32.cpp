// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#include <memory>

#include "detail/embed.hpp"

namespace lui::widgets {
using namespace lui::graphics;
namespace detail {

class HWNDEmbed : public detail::Embed {
public:
    HWNDEmbed (lui::widgets::Embed& o) : detail::Embed (o) {}
    ~HWNDEmbed() = default;

    void* native_view() const noexcept { return nullptr; }

    void view_changed() {
        if (attachment == nullptr)
            return;

        auto view = owner.find_view();
        if (current_view != view) {
            current_view = view;
            if (current_view != nullptr) {
                // add a sub window?
            } else {
                // remove it
            }
        }
    }

private:
    class Attachment {
    public:
        Attachment() {}
        ~Attachment() {}
    };

    lui::widgets::View* current_view { nullptr };
    std::shared_ptr<Attachment> attachment;
};

std::unique_ptr<detail::Embed> Embed::create (lui::widgets::Embed& owner) {
    return std::make_unique<detail::HWNDEmbed> (owner);
}

} // namespace detail
} // namespace lui::widgets
