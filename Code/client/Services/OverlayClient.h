#pragma once

#include "OverlayClient.hpp"

struct TransportService;

// The add-on ships beside the official Skyrim Together files without replacing them,
// so its overlay UI and CEF helper process have their own names.
inline constexpr wchar_t kOverlayUiFolder[] = L"UIButBetter";
inline constexpr wchar_t kOverlayProcessName[] = L"TPProcessButBetter.exe";

namespace TiltedPhoques
{
struct OverlayRenderHandler;
}

/**
 * @brief Renders the UI overlay.
 */
struct OverlayClient : TiltedPhoques::OverlayClient
{
    OverlayClient(TransportService& aTransport, TiltedPhoques::OverlayRenderHandler* apHandler);
    virtual ~OverlayClient() noexcept;

    // TiltedUI opens UI\index.html; this switches the browser to our own UI folder.
    void OnAfterCreated(CefRefPtr<CefBrowser> aBrowser) override;

    bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefProcessId source_process, CefRefPtr<CefProcessMessage> message) override;

    TP_NOCOPYMOVE(OverlayClient);

private:
    void ProcessConnectMessage(CefRefPtr<CefListValue> aEventArgs);
    void ProcessDisconnectMessage();
    void ProcessRevealPlayersMessage();
    void ProcessChatMessage(CefRefPtr<CefListValue> aEventArgs);
    void ProcessSetTimeCommand(CefRefPtr<CefListValue> aEventArgs);
    void ProcessTeleportMessage(CefRefPtr<CefListValue> aEventArgs);
    void ProcessTradeMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs);
    void ProcessBloodlineMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs);
    void ProcessFastTravelMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs);
    void ProcessEmoteMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs);
    void ProcessToggleDebugUI();
    void ProcessOpenPlayGuide();
    void SetUIVisible(bool aVisible) noexcept;

    TransportService& m_transport;
};
