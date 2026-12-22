// wxl-vulkan-device-window-messages-x86: the window messages of the client's device (DeviceWM, slot 22) as the device
// without D3D9 reads them (extension/src/gx/device/WindowMessages.hpp, used by GxDeviceVk.cpp). The numbers are written
// here as the client's window procedure sends them (WindowProcD3d 0x006A0360), not through the header's names.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "gx/device/WindowMessages.hpp"

#include <string>

using namespace wxl::vulkan::extension::gx::vkdevice::wm;

namespace
{
    /// A shown window of 1280 by 720.
    constexpr Window kShown{ true, false, 1280, 720 };
    /// The same window minimised: no client area.
    constexpr Window kMinimized{ true, true, 0, 0 };

    constexpr Decision kNothing{};
}

TEST_CASE("window messages: the numbers are the client's")
{
    CHECK(kSize == 0u);
    CHECK(kDisplayChange == 1u);
    CHECK(kDestroy == 2u);
    CHECK(kSetFocus == 3u);
    CHECK(kKillFocus == 4u);
    CHECK(kSizeMinimized == 1u);
    CHECK(kSizeMaxHide == 2u);
    CHECK(std::string(Name(0)) == "size");
    CHECK(std::string(Name(1)) == "display change");
    CHECK(std::string(Name(2)) == "destroy");
    CHECK(std::string(Name(3)) == "focus");
    CHECK(std::string(Name(4)) == "focus lost");
    CHECK(std::string(Name(5)) == "?");
}

TEST_CASE("window messages: a size never touches the focus")
{
    // WM_SIZE comes as message 0 at every start and resize: read as a loss of focus, it leaves the client under its
    // background frame limit while its window is in front.
    for (uint32_t kind = 0; kind <= 3; ++kind)
    {
        CAPTURE(kind);
        CHECK(Read(0, kind, kShown).focus == Flag::Keep);
        CHECK(Read(0, kind, kMinimized).focus == Flag::Keep);
    }
}

TEST_CASE("window messages: focus, focus lost and destroy")
{
    CHECK(Read(3, 0, kShown) == Decision{ Flag::Set, Flag::Keep, false });
    CHECK(Read(4, 0, kShown) == Decision{ Flag::Clear, Flag::Keep, false });
    CHECK(Read(2, 0, kShown) == Decision{ Flag::Clear, Flag::Keep, false });
    // The same whatever the window is.
    CHECK(Read(3, 0, kMinimized) == Decision{ Flag::Set, Flag::Keep, false });
    CHECK(Read(4, 0, kMinimized) == Decision{ Flag::Clear, Flag::Keep, false });
    CHECK(Read(2, 0, Window{}) == Decision{ Flag::Clear, Flag::Keep, false });
}

TEST_CASE("window messages: a shown size sets the window visible and fits the images")
{
    CHECK(Read(0, 0, kShown) == Decision{ Flag::Keep, Flag::Set, true });
    // Kind 3: the size WM_ACTIVATE sends when a device that is not windowed is activated.
    CHECK(Read(0, 3, kShown) == Decision{ Flag::Keep, Flag::Set, true });
    // Back from minimised: the window was hidden, the size shows it again.
    CHECK(Read(0, 0, Window{ false, false, 1280, 720 }) == Decision{ Flag::Keep, Flag::Set, true });
}

TEST_CASE("window messages: an empty client area is never fitted")
{
    CHECK(Read(0, 0, Window{ true, false, 0, 0 }) == Decision{ Flag::Keep, Flag::Set, false });
    CHECK(Read(0, 0, Window{ true, false, 1280, 0 }) == Decision{ Flag::Keep, Flag::Set, false });
    CHECK(Read(0, 0, Window{ true, false, 0, 720 }) == Decision{ Flag::Keep, Flag::Set, false });
    // Kind 3 on a window still minimised: its own size follows when it is restored.
    CHECK(Read(0, 3, kMinimized) == Decision{ Flag::Keep, Flag::Set, false });
    CHECK(Read(1, 0, Window{ true, false, 0, 0 }) == kNothing);
}

TEST_CASE("window messages: the hidden kinds")
{
    // Minimised for real: hidden, nothing fitted.
    CHECK(Read(0, 1, kMinimized) == Decision{ Flag::Keep, Flag::Clear, false });
    // Behind a maximised window.
    CHECK(Read(0, 2, kShown) == Decision{ Flag::Keep, Flag::Clear, false });
    CHECK(Read(0, 2, kMinimized) == Decision{ Flag::Keep, Flag::Clear, false });
    // Kind 1 from WM_ACTIVATE (a device that is not windowed loses the activation): the window is still on the screen
    // and stays drawn; a return by a click sends no size to show it again.
    CHECK(Read(0, 1, kShown) == kNothing);
}

TEST_CASE("window messages: minimise then restore ends visible")
{
    bool visible = true;
    const auto apply = [&](const Decision& d)
    {
        if (d.visible != Flag::Keep) visible = d.visible == Flag::Set;
    };
    apply(Read(0, 1, Window{ visible, true, 0, 0 }));
    CHECK_FALSE(visible);
    apply(Read(4, 0, Window{ visible, true, 0, 0 }));
    apply(Read(3, 0, Window{ visible, true, 0, 0 }));
    CHECK_FALSE(visible);
    const Decision restored = Read(0, 0, Window{ visible, false, 1280, 720 });
    apply(restored);
    CHECK(visible);
    CHECK(restored.fit);
}

TEST_CASE("window messages: a display change fits a visible window only")
{
    CHECK(Read(1, 0, kShown) == Decision{ Flag::Keep, Flag::Keep, true });
    CHECK(Read(1, 0, Window{ false, false, 1280, 720 }) == kNothing);
    CHECK(Read(1, 0, kMinimized) == kNothing);
}

TEST_CASE("window messages: an unknown message does nothing")
{
    CHECK(Read(5, 0, kShown) == kNothing);
    CHECK(Read(0xFFFFFFFFu, 1, kShown) == kNothing);
}

namespace
{
    /// The display running with images of 1280 by 720, between two frames.
    constexpr Images kIdle{ true, 1280, 720, false, false, 0 };

    /// The device's side of a fit, as GxDeviceVk.cpp runs it, on made-up images: what was done, in order.
    struct Rig
    {
        Images      images = kIdle;
        bool        sizePending = false;
        std::string done;

        void FitWindow(uint32_t w, uint32_t h)
        {
            const FitStep step = Fit(w, h, images);
            sizePending        = step == FitStep::Later;
            if (step == FitStep::Nothing || step == FitStep::Later) return;
            if (step == FitStep::EndFrameResize)
            {
                done += "end-frame ";
                images.frameBytes = 0;
            }
            done += "resize ";
            images.width  = w;
            images.height = h;
        }

        /// A present: the frame goes to the screen with the device busy, then a size kept meanwhile is fitted.
        void Present(uint32_t w, uint32_t h)
        {
            images.busy = false;
            images.frameBytes = 0;
            images.frameOpen  = false;
            done += "present ";
            if (sizePending) FitWindow(w, h);
            images.frameOpen = true;
        }
    };
}

TEST_CASE("window fit: nothing without a display, a client area or a new size")
{
    CHECK(Fit(1600, 900, Images{}) == FitStep::Nothing);
    CHECK(Fit(0, 0, kIdle) == FitStep::Nothing);
    CHECK(Fit(1600, 0, kIdle) == FitStep::Nothing);
    CHECK(Fit(1280, 720, kIdle) == FitStep::Nothing);
    CHECK(Fit(1600, 900, kIdle) == FitStep::Resize);
}

TEST_CASE("window fit: a frame the engine has begun is ended before the resize")
{
    // A frame open with nothing in the stream yet: the engine is between two frames and takes the size.
    CHECK(Fit(1600, 900, Images{ true, 1280, 720, false, true, 0 }) == FitStep::Resize);
    // Part of the frame is in the stream: the engine is in that frame and would not answer a resize before its end.
    CHECK(Fit(1600, 900, Images{ true, 1280, 720, false, true, 65536 }) == FitStep::EndFrameResize);
    // The same size asks nothing of the engine, whatever the frame.
    CHECK(Fit(1280, 720, Images{ true, 1280, 720, false, true, 65536 }) == FitStep::Nothing);

    Rig rig;
    rig.images.frameOpen  = true;
    rig.images.frameBytes = 65536;
    rig.FitWindow(1600, 900);
    CHECK(rig.done == "end-frame resize ");
    CHECK_FALSE(rig.sizePending);
    // The next size of the drag finds the frame begun again with nothing sent.
    rig.FitWindow(1602, 901);
    CHECK(rig.done == "end-frame resize resize ");
}

TEST_CASE("window fit: a size that comes while the device is busy waits for the end of the present")
{
    Rig rig;
    rig.images.busy       = true;  // a present under way, or DeviceSetFormat
    rig.images.frameOpen  = true;
    rig.images.frameBytes = 65536;
    rig.FitWindow(1600, 900);
    CHECK(rig.done.empty());
    CHECK(rig.sizePending);
    // Busy wins over everything, the same size included: the images are not read while they are made.
    CHECK(Fit(1280, 720, rig.images) == FitStep::Later);
    CHECK(Fit(0, 0, rig.images) == FitStep::Later);

    rig.Present(1600, 900);
    CHECK(rig.done == "present resize ");
    CHECK_FALSE(rig.sizePending);
    CHECK(rig.images.width == 1600u);

    // Nothing kept: a present fits nothing.
    rig.Present(1920, 1080);
    CHECK(rig.done == "present resize present ");

    // Kept, but the window is back at the images' size at the present: nothing, and nothing kept.
    rig.images.busy = true;
    rig.FitWindow(1920, 1080);
    CHECK(rig.sizePending);
    rig.Present(1600, 900);
    CHECK(rig.done == "present resize present present ");
    CHECK_FALSE(rig.sizePending);
}

TEST_CASE("window log: a run of sizes gets its first line and one line for the rest")
{
    LogRun run;
    CHECK(run.Line(3, 0, 1280, 720));  // focus
    CHECK(run.Line(0, 0, 1290, 726));  // the first size of a drag
    uint32_t lines = 2;
    for (uint32_t i = 1; i <= 200; ++i) lines += run.Line(0, 0, 1290 + i, 726 + i) ? 1u : 0u;
    CHECK(lines == 2u);
    CHECK(run.skipped == 200u);
    CHECK(run.width == 1490u);
    CHECK(run.height == 926u);
    // Another message ends the run: it gets its line, the run's line comes before.
    CHECK(run.Line(4, 0, 1490, 926));
    CHECK(run.skipped == 200u);
    run.End();
    CHECK(run.skipped == 0u);
    // A lone size is not a run.
    CHECK(run.Line(0, 0, 1490, 926));
    CHECK(run.Line(3, 0, 1490, 926));
    CHECK(run.skipped == 0u);
    // The hidden kinds are no part of a run: minimise then restore gets both lines.
    CHECK(run.Line(0, 1, 0, 0));
    CHECK(run.Line(0, 0, 1490, 926));
    CHECK_FALSE(run.Line(0, 3, 1490, 926));
    CHECK(run.Line(0, 2, 1490, 926));
}
