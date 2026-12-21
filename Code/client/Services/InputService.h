#pragma once

struct OverlayService;

/**
 * @brief Handles input handling for the UI.
 */
struct InputService
{
    InputService(OverlayService& aOverlay) noexcept;
    ~InputService() noexcept;

    static LRESULT WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    // Shows or hides the overlay with its cursor, as the F2 key does (the emote wheel opens it this way).
    static void SetOverlayActive(bool aActive) noexcept;

    TP_NOCOPYMOVE(InputService);
};
