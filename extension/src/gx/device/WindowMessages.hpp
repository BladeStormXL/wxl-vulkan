// The window messages the client's window procedure hands to its device (slot 22, DeviceWM), and what the device
// without D3D9 does with each. Without the SDK and without client state: the x86 tests read it alone
// (tests/extension/WindowMessageTest.cpp).
//
// Client build 12340. WindowProcD3d 0x006A0360 sends DeviceWM(message, param1, param2):
//   WM_SIZE           0 (size), param1 a CRect* {0, 0, client height, client width}, param2 the kind: 1 for
//                     SIZE_MINIMIZED, 2 for SIZE_MAXHIDE, else 0;
//   WM_ACTIVATE       only when the device is not windowed (CGxDevice::IDevIsWindowed 0x00682D40): WA_INACTIVE sends a
//                     size of 0 by 0 with kind 1, WA_ACTIVE a size of the window's rectangle with kind 3. WA_CLICKACTIVE
//                     sends nothing;
//   WM_DISPLAYCHANGE  1 (display change), only when the device is not windowed, param1 a CRect* of the new screen size;
//   WM_DESTROY        2 (destroy);
//   WM_SETFOCUS       3 (focus);
//   WM_KILLFOCUS      4 (focus lost).
// The client's own device, CGxDeviceD3d9Ex::DeviceWM 0x006A1DC0: a size of kind 1 or 2 clears m_windowVisible, any other
// sets it, takes the rectangle as the default window and resets the D3D9 device, and a reset that succeeds sets
// m_windowFocus (CGxDeviceD3d::ISetWindowFocus 0x0069FE10 with 1); a display change takes the rectangle when the window
// is visible; destroy and focus lost clear m_windowFocus; focus sets it. CGxDevice::WaitForFPSCap 0x006836D0 reads
// m_windowFocus to apply the background frame limit.

#pragma once

#include <cstdint>

namespace wxl::vulkan::extension::gx::vkdevice::wm
{
    /// The first argument of DeviceWM.
    enum Message : uint32_t
    {
        kSize          = 0,
        kDisplayChange = 1,
        kDestroy       = 2,
        kSetFocus      = 3,
        kKillFocus     = 4,
    };

    /// The third argument of a size message: the two kinds that hide the window. Any other value (0, 3) shows it.
    enum SizeKind : uint32_t
    {
        kSizeMinimized = 1,
        kSizeMaxHide   = 2,
    };

    constexpr const char* Name(uint32_t message)
    {
        switch (message)
        {
            case kSize: return "size";
            case kDisplayChange: return "display change";
            case kDestroy: return "destroy";
            case kSetFocus: return "focus";
            case kKillFocus: return "focus lost";
            default: return "?";
        }
    }

    /// What the device knows of its window when the message comes.
    struct Window
    {
        bool     visible      = false;  ///< m_windowVisible
        bool     minimized    = false;  ///< the window is minimised (IsIconic)
        uint32_t clientWidth  = 0;      ///< the window's client area as it is now; 0 without a window
        uint32_t clientHeight = 0;
    };

    enum class Flag : uint8_t
    {
        Keep,
        Clear,
        Set,
    };

    struct Decision
    {
        Flag focus   = Flag::Keep;  ///< m_windowFocus
        Flag visible = Flag::Keep;  ///< m_windowVisible
        /// The default window and the images are brought to the window's client area.
        bool fit = false;

        constexpr bool operator==(const Decision&) const = default;
    };

    /// What a message does to the device. Where this device leaves the client's:
    ///   - the sizes come from the window's client area, not from the message's rectangle: the rectangle of a display
    ///     change is the screen's and the one of kind 3 is in screen coordinates, while the images shown must have the
    ///     size of the window;
    ///   - a size never touches m_windowFocus. The client's device sets it after the reset of a shown size; here it
    ///     would mark as focused a window that is resized or restored while another one has the focus, and lift the
    ///     background frame limit until the next focus message;
    ///   - an empty client area is never fitted: the images keep their size;
    ///   - a size of kind 1 while the window is not minimised is ignored. It is the one WM_ACTIVATE sends when a device
    ///     that is not windowed loses the activation: D3D9 then minimises its exclusive window, while this device's
    ///     window stays on the screen and goes on being drawn. Honouring it would also leave the window undrawn for
    ///     good after a return by a click (WA_CLICKACTIVE sends no size), since the client paints only a visible window.
    constexpr Decision Read(uint32_t message, uint32_t kind, const Window& window)
    {
        const bool area = window.clientWidth != 0 && window.clientHeight != 0;
        Decision   d;
        switch (message)
        {
            case kSize:
                if (kind == kSizeMaxHide || (kind == kSizeMinimized && window.minimized))
                {
                    d.visible = Flag::Clear;
                }
                else if (kind != kSizeMinimized)
                {
                    d.visible = Flag::Set;
                    d.fit     = area;
                }
                break;
            case kDisplayChange: d.fit = window.visible && area; break;
            case kDestroy:
            case kKillFocus: d.focus = Flag::Clear; break;
            case kSetFocus: d.focus = Flag::Set; break;
            default: break;
        }
        return d;
    }

    /// What the device holds when its images are to be fitted to the window.
    struct Images
    {
        bool     started    = false;  ///< the display runs
        uint32_t width      = 0;      ///< the images' size
        uint32_t height     = 0;
        bool     busy       = false;  ///< DeviceSetFormat handles the window, or a frame is on its way to the screen
        bool     frameOpen  = false;  ///< a frame is being recorded
        uint32_t frameBytes = 0;      ///< bytes of that frame already written into the stream
    };

    enum class FitStep : uint8_t
    {
        Nothing,         ///< same size, no client area, or no display yet
        Later,           ///< kept for the end of the present (or dropped by DeviceSetFormat, which sizes the images itself)
        Resize,          ///< now: the engine has not begun the frame
        EndFrameResize,  ///< the open frame ended and waited for, the images resized, the frame begun again
    };

    /// How the images take the window's client area. The engine takes a new size only between two frames, with nothing
    /// of the next one in the stream; a frame under way has bytes there as soon as it passed the size at which the
    /// stream is fed while the frame is recorded (draws made before the paint, a large texture level). Such a frame is
    /// ended first, as a read of the screen's pixels ends it. The size is not left for the next present: the client's
    /// own size event, handled right after the message, reads the default window.
    constexpr FitStep Fit(uint32_t clientWidth, uint32_t clientHeight, const Images& images)
    {
        if (images.busy) return FitStep::Later;
        if (!images.started || !clientWidth || !clientHeight) return FitStep::Nothing;
        if (clientWidth == images.width && clientHeight == images.height) return FitStep::Nothing;
        return images.frameOpen && images.frameBytes ? FitStep::EndFrameResize : FitStep::Resize;
    }

    /// The log's lines for the window's messages: a run of shown sizes, as the drag of a border sends, gets a line for
    /// its first message, then one line for the rest when another message ends it.
    struct LogRun
    {
        bool     inRun   = false;  ///< the last message was a shown size
        uint32_t skipped = 0;      ///< sizes of the run without a line
        uint32_t width   = 0;      ///< the client area at the last of them
        uint32_t height  = 0;

        /// True when the message gets a line of its own. Read `skipped` first: when it is not 0 and the answer is true,
        /// the run's line comes before, and End() after it.
        constexpr bool Line(uint32_t message, uint32_t kind, uint32_t clientWidth, uint32_t clientHeight)
        {
            const bool shownSize = message == kSize && kind != kSizeMinimized && kind != kSizeMaxHide;
            if (shownSize && inRun)
            {
                ++skipped;
                width  = clientWidth;
                height = clientHeight;
                return false;
            }
            inRun = shownSize;
            return true;
        }

        constexpr void End() { skipped = 0; }
    };
}
