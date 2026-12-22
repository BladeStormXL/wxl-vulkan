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
// sets it, takes the rectangle as the default window and resets the D3D9 device; a display change takes the rectangle
// when the window is visible; destroy and focus lost clear m_windowFocus; focus sets it. A size never touches
// m_windowFocus, which CGxDevice::WaitForFPSCap 0x006836D0 reads to apply the background frame limit.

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
}
