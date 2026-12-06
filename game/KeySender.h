// AutoReflex - KeySender
// Keyboard and mouse bindings sent through Windows SendInput.

#pragma once

#include <windows.h>

namespace AutoReflex {
namespace Game {

inline bool IsBoundKey(WORD vk)
{
    return vk > 0 && vk < 0xFF;
}

inline bool PressKey(WORD vk, decltype(&::SendInput) sendInput = &::SendInput)
{
    if (!IsBoundKey(vk)) return false;

    INPUT events[2]{};
    DWORD down = 0;
    DWORD up = 0;
    DWORD mouseButton = 0;
    switch (vk) {
        case VK_LBUTTON: down = MOUSEEVENTF_LEFTDOWN; up = MOUSEEVENTF_LEFTUP; break;
        case VK_RBUTTON: down = MOUSEEVENTF_RIGHTDOWN; up = MOUSEEVENTF_RIGHTUP; break;
        case VK_MBUTTON: down = MOUSEEVENTF_MIDDLEDOWN; up = MOUSEEVENTF_MIDDLEUP; break;
        case VK_XBUTTON1:
        case VK_XBUTTON2:
            down = MOUSEEVENTF_XDOWN;
            up = MOUSEEVENTF_XUP;
            mouseButton = vk == VK_XBUTTON1 ? XBUTTON1 : XBUTTON2;
            break;
    }
    if (down) {
        events[0].type = events[1].type = INPUT_MOUSE;
        events[0].mi.dwFlags = down;
        events[1].mi.dwFlags = up;
        events[0].mi.mouseData = events[1].mi.mouseData = mouseButton;
    } else {
        events[0].type = events[1].type = INPUT_KEYBOARD;
        events[0].ki.wVk = events[1].ki.wVk = vk;
        events[1].ki.dwFlags = KEYEVENTF_KEYUP;
    }

    const UINT accepted = sendInput(2, events, sizeof(INPUT));
    // A partial submission already pressed the binding. Try to release it.
    if (accepted == 1) sendInput(1, &events[1], sizeof(INPUT));
    return accepted != 0;
}

} // namespace Game
} // namespace AutoReflex
