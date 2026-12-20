// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/widgets/export.hpp>
#include <lui/widgets/ranged.hpp>

namespace lui::widgets {
using namespace lui::graphics;

/** A type of dial. Like a Knob on a synth.
    @ingroup widgets
    @headerfile lui/widgets/slider.hpp
*/
class LUI_WIDGETS_API Dial : public Ranged {
public:
    Dial();
    virtual ~Dial();

private:
    class Impl;
    std::unique_ptr<Impl> impl;

    /** @private */
    bool obstructed (int x, int y) override;
    /** @private */
    void paint (Graphics& g) override;
    /** @private */
    void resized() override;
    /** @private */
    void pressed (const Event&) override;
    /** @private */
    void drag (const Event&) override;
};

} // namespace lui::widgets
