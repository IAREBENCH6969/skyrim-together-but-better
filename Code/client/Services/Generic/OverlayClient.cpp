#include <TiltedOnlinePCH.h>

#include <OverlayRenderHandler.hpp>
#include <TiltedCore/Filesystem.hpp>
#include <DInputHook.hpp>

#include <Services/OverlayClient.h>
#include <Services/TransportService.h>
#include <Services/EmoteService.h>

#include <Messages/SendChatMessageRequest.h>
#include <Messages/TeleportRequest.h>

#include <Events/SetTimeCommandEvent.h>

#include <World.h>

OverlayClient::OverlayClient(TransportService& aTransport, TiltedPhoques::OverlayRenderHandler* apHandler)
    : TiltedPhoques::OverlayClient(apHandler)
    , m_transport(aTransport)
{
}

OverlayClient::~OverlayClient() noexcept
{
}

void OverlayClient::OnAfterCreated(CefRefPtr<CefBrowser> aBrowser)
{
    TiltedPhoques::OverlayClient::OnAfterCreated(aBrowser);

    auto url = (TiltedPhoques::GetPath() / kOverlayUiFolder / L"index.html").generic_wstring();
    for (size_t pos = url.find(L' '); pos != std::wstring::npos; pos = url.find(L' ', pos + 3))
        url.replace(pos, 1, L"%20");
    url.insert(0, L"file:///");
    aBrowser->GetMainFrame()->LoadURL(url);
    spdlog::info(L"Overlay: loading {}", url);
}

bool OverlayClient::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefProcessId source_process, CefRefPtr<CefProcessMessage> message)
{
    if (message->GetName() == "ui-event")
    {
        auto pArguments = message->GetArgumentList();

        auto eventName = pArguments->GetString(0).ToString();
        auto eventArgs = pArguments->GetList(1);

        spdlog::info(eventName);
        spdlog::info(eventArgs->GetString(0).ToString());
        spdlog::info(std::to_string(eventArgs->GetInt(1)));
        spdlog::info(eventArgs->GetString(2).ToString());

#ifndef PUBLIC_BUILD
        LOG(INFO) << "event=ui_event name=" << eventName;
#endif

        if (eventName == "connect")
            ProcessConnectMessage(eventArgs);
        else if (eventName == "disconnect")
            ProcessDisconnectMessage();
        else if (eventName == "revealPlayers")
            ProcessRevealPlayersMessage();
        else if (eventName == "sendMessage")
            ProcessChatMessage(eventArgs);
        else if (eventName == "setTime")
            ProcessSetTimeCommand(eventArgs);
        else if (eventName == "launchParty")
            World::Get().GetPartyService().CreateParty();
        else if (eventName == "leaveParty")
            World::Get().GetPartyService().LeaveParty();
        else if (eventName == "createPartyInvite")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetPartyService().CreateInvite(aPlayerId);
        }
        else if (eventName == "acceptPartyInvite")
        {
            uint32_t aInviterId = eventArgs->GetInt(0);
            // push to main thread because the party service has to check validity of invite thread safely
            World::Get().GetRunner().Queue([aInviterId]() { World::Get().GetPartyService().AcceptInvite(aInviterId); });
        }
        else if (eventName == "kickPartyMember")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetPartyService().KickPartyMember(aPlayerId);
        }
        else if (eventName == "changePartyLeader")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetPartyService().ChangePartyLeader(aPlayerId);
        }
        else if (eventName.starts_with("trade"))
            ProcessTradeMessage(eventName, eventArgs);
        else if (eventName.starts_with("fastTravel"))
            ProcessFastTravelMessage(eventName, eventArgs);
        else if (eventName.starts_with("emote"))
            ProcessEmoteMessage(eventName, eventArgs);
        else if (eventName.starts_with("bloodline"))
            ProcessBloodlineMessage(eventName, eventArgs);
        else if (eventName == "teleportToPlayer")
            ProcessTeleportMessage(eventArgs);
        else if (eventName == "toggleDebugUI")
            ProcessToggleDebugUI();
        else if (eventName == "openPlayGuide")
            ProcessOpenPlayGuide();

        return true;
    }

    return false;
}

void OverlayClient::ProcessConnectMessage(CefRefPtr<CefListValue> aEventArgs)
{
    std::string baseIp = aEventArgs->GetString(0);
    if (baseIp == "localhost")
    {
        baseIp = "127.0.0.1";
    }

    uint16_t port = aEventArgs->GetInt(1) ? aEventArgs->GetInt(1) : 10578;
    World::Get().GetTransport().SetServerPassword(aEventArgs->GetString(2));

    std::string endpoint = baseIp + ":" + std::to_string(port);

    World::Get().GetRunner().Queue([endpoint] { World::Get().GetTransport().Connect(endpoint); });
}

void OverlayClient::ProcessDisconnectMessage()
{
    World::Get().GetRunner().Queue([]() { World::Get().GetTransport().Close(); });
}

void OverlayClient::ProcessRevealPlayersMessage()
{
    SetUIVisible(false);
    World::Get().GetMagicService().StartRevealingOtherPlayers();
}

void OverlayClient::ProcessChatMessage(CefRefPtr<CefListValue> aEventArgs)
{
    std::string contents = aEventArgs->GetString(1).ToString();
    if (!contents.empty())
    {
        SendChatMessageRequest messageRequest;
        messageRequest.MessageType = static_cast<ChatMessageType>(aEventArgs->GetInt(0));
        messageRequest.ChatMessage = contents;

        spdlog::info(L"Send chat message of type {}: '{}' ", messageRequest.MessageType, aEventArgs->GetString(1).ToWString());

        m_transport.Send(messageRequest);
    }
}

void OverlayClient::ProcessSetTimeCommand(CefRefPtr<CefListValue> aEventArgs)
{
    const uint8_t hours = static_cast<uint8_t>(aEventArgs->GetInt(0));
    const uint8_t minutes = static_cast<uint8_t>(aEventArgs->GetInt(1));
    const uint32_t senderId = m_transport.GetLocalPlayerId();
    World::Get().GetDispatcher().trigger(SetTimeCommandEvent(hours, minutes, senderId));
}

void OverlayClient::ProcessTeleportMessage(CefRefPtr<CefListValue> aEventArgs)
{
    TeleportRequest request{};
    request.PlayerId = aEventArgs->GetInt(0);

    m_transport.Send(request);
}

void OverlayClient::ProcessTradeMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs)
{
    const int cFirst = aEventArgs->GetSize() > 0 ? aEventArgs->GetInt(0) : 0;
    const int cSecond = aEventArgs->GetSize() > 1 ? aEventArgs->GetInt(1) : 0;
    const bool cFlag = aEventArgs->GetSize() > 0 && aEventArgs->GetBool(0);

    // The trade service touches the inventory and the network, so run on the game thread.
    World::Get().GetRunner().Queue([acEventName, cFirst, cSecond, cFlag]() {
        auto& trade = World::Get().GetTradeService();
        if (acEventName == "tradeInvite")
            trade.Invite(cFirst);
        else if (acEventName == "tradeAccept")
            trade.Accept(cFirst);
        else if (acEventName == "tradeDecline")
            trade.Decline(cFirst);
        else if (acEventName == "tradeCancel")
            trade.Cancel();
        else if (acEventName == "tradeSetOffer")
            trade.SetOfferCount(cFirst, cSecond);
        else if (acEventName == "tradeSetReady")
            trade.SetReady(cFlag);
    });
}

void OverlayClient::ProcessBloodlineMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs)
{
    const int cPlayerId = aEventArgs->GetSize() > 0 ? aEventArgs->GetInt(0) : 0;
    const int cGift = aEventArgs->GetSize() > 1 ? aEventArgs->GetInt(1) : 0;
    if (cGift < 0 || cGift >= static_cast<int>(BloodGift::Count))
        return;

    // The bloodline service reads the player's spells and race and talks to the network, so run on the game thread.
    World::Get().GetRunner().Queue([acEventName, cPlayerId, cGift]() {
        auto& bloodline = World::Get().GetBloodlineService();
        if (acEventName == "bloodlineAsk")
            bloodline.Ask(cPlayerId, static_cast<BloodGift>(cGift));
        else if (acEventName == "bloodlineAccept")
            bloodline.Accept(cPlayerId);
        else if (acEventName == "bloodlineDecline")
            bloodline.Decline(cPlayerId);
        else if (acEventName == "bloodlineCancel")
            bloodline.Cancel();
    });
}

void OverlayClient::ProcessFastTravelMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs)
{
    const uint32_t cPlayerId = aEventArgs->GetSize() > 0 ? static_cast<uint32_t>(aEventArgs->GetInt(0)) : 0;

    // Joining sends a teleport request and reads the player's state, so run on the game thread.
    World::Get().GetRunner().Queue([acEventName, cPlayerId]() {
        auto& fastTravel = World::Get().GetFastTravelService();
        if (acEventName == "fastTravelJoin")
            fastTravel.Join(cPlayerId);
        else if (acEventName == "fastTravelDecline")
            fastTravel.Decline(cPlayerId);
    });
}

void OverlayClient::ProcessEmoteMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs)
{
    const String cEvent = aEventArgs->GetSize() > 0 ? String(aEventArgs->GetString(0).ToString()) : String();

    // Emotes play animations and the wheel toggles the overlay, so run on the game thread.
    World::Get().GetRunner().Queue([acEventName, cEvent]() {
        auto& emotes = World::Get().ctx().at<EmoteService>();
        if (acEventName == "emotePlay")
            emotes.Play(cEvent);
        else if (acEventName == "emoteStop")
            emotes.Stop();
        else if (acEventName == "emoteWheelClose")
            emotes.CloseWheel();
    });
}

void OverlayClient::ProcessToggleDebugUI()
{
    World::Get().GetDebugService().m_showDebugStuff = !World::Get().GetDebugService().m_showDebugStuff;
}

void OverlayClient::ProcessOpenPlayGuide()
{
    ShellExecuteW(nullptr, L"open", LR"(https://wiki.tiltedphoques.com/tilted-online/general-information/playguide)", nullptr, nullptr, SW_SHOWNORMAL);
}

void OverlayClient::SetUIVisible(bool aVisible) noexcept
{
    auto pRenderer = GetOverlayRenderHandler();
    if (!pRenderer)
        return;

    TiltedPhoques::DInputHook::Get().SetEnabled(aVisible);
    World::Get().GetOverlayService().SetActive(aVisible);
    pRenderer->SetCursorVisible(aVisible);
}
