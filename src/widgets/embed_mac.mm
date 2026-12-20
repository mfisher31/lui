// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/widgets/embed.hpp>
#include <lui/graphics/rectangle.hpp>
#include <lui/widgets/view.hpp>

#include <Cocoa/Cocoa.h>
#include <iostream>

#include "detail/embed.hpp"

namespace lui::widgets {
using namespace lui::graphics;
namespace detail
{

class NSViewEmbed : public detail::Embed
{
   public:
    NSViewEmbed(lui::widgets::Embed& o) : detail::Embed(o) {}
    ~NSViewEmbed() { current_view = nullptr; }

   private:
    class Attachment
    {
       public:
        Attachment(NSView* v) : view(v)
        {
            [view retain];
            [view setPostsFrameChangedNotifications:YES];
        }

        ~Attachment()
        {
            if (view != nullptr)
            {
                [view release];
            }
        }

        NSView* view{nullptr};
    };

    lui::widgets::View* current_view{nullptr};
    std::shared_ptr<Attachment> attachment;
};

std::unique_ptr<detail::Embed> Embed::create(lui::widgets::Embed& owner)
{
    return std::make_unique<detail::NSViewEmbed>(owner);
}

} /* namespace detail */
} // namespace lui::widgets
