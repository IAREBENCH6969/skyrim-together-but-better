#include <TiltedOnlinePCH.h>

#include <Services/FastTravelService.h>

#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/RideService.h>
#include <Services/TransportService.h>
#include <World.h>

#include <Components.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/FastTravelRequest.h>
#include <Messages/NotifyFastTravel.h>
#include <Messages/TeleportRequest.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>

#include <OverlayApp.hpp>

#include <cmath>

namespace
{
// How long the party has to answer.
constexpr auto kOfferLifetime = 60s;
// In game, while an offer is pending: Y joins, N declines (neither is bound in the base game). Read as virtual keys,
// like the ride service's E, so the overlay and the console don't see them as game input first.
constexpr int kJoinKey = 'Y';
constexpr int kDeclineKey = 'N';
// How far to the side of the player we joined we stand (game units, about 1.5 m), and how close our copy of them
// has to be for us to count as arrived. We stop trying after a while (they may have moved on).
constexpr float kBesideDistance = 110.f;
constexpr float kArrivedDistance = 600.f;
constexpr auto kPlaceBesideTimeout = 20s;
// When to check where a join left us.
constexpr auto kJoinCheckDelay = 6s;

void Hud(const std::string& acMessage) noexcept
{
    Utils::ShowHudMessage(String(acMessage));
}

void Execute(const char* acpEvent, CefRefPtr<CefListValue> apArguments) noexcept
{
    if (auto* pApp = World::Get().GetOverlayService().GetOverlayApp())
        pApp->ExecuteAsync(acpEvent, apArguments);
}

// The game window has focus and nothing is open on top of the game (overlay, console, menus).
bool PlayerIsInGame() noexcept
{
    DWORD processId = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &processId);
    if (processId != GetCurrentProcessId())
        return false;
    if (World::Get().GetOverlayService().GetActive())
        return false;
    UI* pUI = UI::Get();
    return pUI && pUI->numPausesGame == 0 && !pUI->modal && !pUI->GetMenuOpen("Console") && !pUI->IsUnpausedMenuOpen();
}

bool IsOnMount(const Actor* apActor) noexcept
{
    const void* cpFunction = apActor ? World::Get().ctx().at<PapyrusService>().Get("Actor", "IsOnMount") : nullptr;
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, Actor> isOnMount(cpFunction);
    return isOnMount(apActor);
}

bool KeyPressed(int aKey, bool& aWasDown) noexcept
{
    const bool cDown = (GetAsyncKeyState(aKey) & 0x8000) != 0;
    const bool cPressed = cDown && !aWasDown;
    aWasDown = cDown;
    return cPressed;
}

bool HasName(const char* acpName) noexcept
{
    return acpName && *acpName;
}
} // namespace

FastTravelService::FastTravelService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&FastTravelService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&FastTravelService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifyFastTravel>().connect<&FastTravelService::OnNotifyFastTravel>(this);

    EventDispatcherManager::Get()->fastTravelEndEvent.RegisterSink(this);
}

FastTravelService::~FastTravelService() noexcept
{
    EventDispatcherManager::Get()->fastTravelEndEvent.UnRegisterSink(this);
}

BSTEventResult FastTravelService::OnEvent(const TESFastTravelEndEvent*, const EventDispatcher<TESFastTravelEndEvent>*)
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const String cPlace = CurrentPlaceName();
    if (pPlayer)
        spdlog::info("[FastTravelService]: fast travel ended at '{}' ({:.0f}, {:.0f}, {:.0f})", cPlace.c_str(), pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);

    // Only the party hears about it; the server checks again.
    if (!m_transport.IsOnline() || !m_world.GetPartyService().IsInParty())
        return BSTEventResult::kOk;

    FastTravelRequest request;
    request.Destination = cPlace;
    if (pPlayer)
        request.Position = glm::vec3(pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);
    m_transport.Send(request);
    return BSTEventResult::kOk;
}

void FastTravelService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();

    if (m_joinedPlayerId && !m_placedBeside)
    {
        if (cNow - m_joinTime < kPlaceBesideTimeout)
            PlaceBesideJoined();
        else
            m_placedBeside = true;
    }

    if (m_joinedPlayerId && cNow >= m_joinCheck)
    {
        if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        {
            const NiPoint3 cSelf = pPlayer->position;
            float distance = -1.f;
            auto view = m_world.view<FormIdComponent, PlayerComponent>();
            for (auto entity : view)
            {
                if (view.get<PlayerComponent>(entity).Id != m_joinedPlayerId)
                    continue;
                if (auto* pOther = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id)))
                    distance = std::hypot(pOther->position.x - cSelf.x, pOther->position.y - cSelf.y, pOther->position.z - cSelf.z);
            }
            spdlog::info("[FastTravelService]: after joining player {}: at ({:.0f}, {:.0f}, {:.0f}) in '{}', {:.0f} units from them", m_joinedPlayerId, cSelf.x, cSelf.y, cSelf.z,
                         CurrentPlaceName().c_str(), distance);
        }
        m_joinedPlayerId = 0;
    }

    if (!m_pending.PlayerId)
    {
        m_joinWasDown = m_declineWasDown = false;
        return;
    }

    if (cNow >= m_pending.Expiry)
    {
        Hud(fmt::format("The offer to join {} expired", m_pending.Name.c_str()));
        Close("expired");
        return;
    }

    const bool cJoin = KeyPressed(kJoinKey, m_joinWasDown);
    const bool cDecline = KeyPressed(kDeclineKey, m_declineWasDown);
    if (!PlayerIsInGame())
        return;
    if (cJoin)
        Join(m_pending.PlayerId);
    else if (cDecline)
        Decline(m_pending.PlayerId);
}

void FastTravelService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    if (m_pending.PlayerId)
        Close("disconnected");
    m_joinedPlayerId = 0;
}

void FastTravelService::OnNotifyFastTravel(const NotifyFastTravel& acMessage) noexcept
{
    if (acMessage.PlayerId == m_transport.GetLocalPlayerId())
        return;

    // A newer trip replaces an older offer.
    if (m_pending.PlayerId)
        Close("replaced");
    m_pending.PlayerId = acMessage.PlayerId;
    m_pending.Name = acMessage.Username.empty() ? String("A party member") : acMessage.Username;
    m_pending.Destination = acMessage.Destination.empty() ? String("somewhere") : acMessage.Destination;
    m_pending.Expiry = std::chrono::steady_clock::now() + kOfferLifetime;

    spdlog::info("[FastTravelService]: player {} ({}) fast traveled to '{}', offering to join", acMessage.PlayerId, m_pending.Name.c_str(), m_pending.Destination.c_str());

    Hud(fmt::format("{} fast traveled to {}. Join them? Press Y to join, N to decline, or answer in the overlay.", m_pending.Name.c_str(), m_pending.Destination.c_str()));

    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, acMessage.PlayerId);
    pArguments->SetString(1, m_pending.Name.c_str());
    pArguments->SetString(2, m_pending.Destination.c_str());
    Execute("fastTravelInvite", pArguments);
}

void FastTravelService::Join(uint32_t aPlayerId) noexcept
{
    if (!m_pending.PlayerId || m_pending.PlayerId != aPlayerId)
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !m_transport.IsOnline())
        return;

    // The offer stays open: they can join once the fight is over or they got off.
    if (pPlayer->IsInCombat())
    {
        spdlog::info("[FastTravelService]: join refused, in combat");
        Hud(fmt::format("You can't join {} while in combat", m_pending.Name.c_str()));
        return;
    }
    if (IsOnMount(pPlayer) || m_world.GetRideService().IsLocalPassenger())
    {
        spdlog::info("[FastTravelService]: join refused, mounted");
        Hud(fmt::format("Get off your horse to join {}", m_pending.Name.c_str()));
        return;
    }

    spdlog::info("[FastTravelService]: joining player {} ({}) at '{}', from ({:.0f}, {:.0f}, {:.0f})", aPlayerId, m_pending.Name.c_str(), m_pending.Destination.c_str(), pPlayer->position.x,
                 pPlayer->position.y, pPlayer->position.z);
    Hud(fmt::format("Joining {} at {}", m_pending.Name.c_str(), m_pending.Destination.c_str()));

    // The player list's "teleport to player": the server answers with where they are now, and we go there.
    TeleportRequest request{};
    request.PlayerId = aPlayerId;
    m_transport.Send(request);

    m_joinedPlayerId = aPlayerId;
    m_placedBeside = false;
    m_joinTime = std::chrono::steady_clock::now();
    m_joinCheck = m_joinTime + kJoinCheckDelay;
    Close("joined");
}

void FastTravelService::Decline(uint32_t aPlayerId) noexcept
{
    if (!m_pending.PlayerId || m_pending.PlayerId != aPlayerId)
        return;

    spdlog::info("[FastTravelService]: declined to join player {} ({})", aPlayerId, m_pending.Name.c_str());
    Hud(fmt::format("You stay here; {} travels on alone", m_pending.Name.c_str()));
    Close("declined");
}

void FastTravelService::Close(const char* acpReason) noexcept
{
    auto pArguments = CefListValue::Create();
    pArguments->SetInt(0, m_pending.PlayerId);
    pArguments->SetString(1, acpReason);
    Execute("fastTravelClosed", pArguments);
    m_pending = {};
}

void FastTravelService::PlaceBesideJoined() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->GetParentCellEx())
        return;

    Actor* pOther = nullptr;
    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (auto entity : view)
        if (view.get<PlayerComponent>(entity).Id == m_joinedPlayerId)
            pOther = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
    if (!pOther || !pOther->GetParentCellEx())
        return;

    const NiPoint3 cOther = pOther->position;
    const float cDistance = std::hypot(cOther.x - pPlayer->position.x, cOther.y - pPlayer->position.y, cOther.z - pPlayer->position.z);
    if (cDistance > kArrivedDistance)
        return; // the teleport hasn't landed yet, or their copy is still on its way

    // To their right, facing the way they face.
    const float cHeading = pOther->rotation.z;
    NiPoint3 position = cOther;
    position.x += kBesideDistance * std::cos(cHeading);
    position.y -= kBesideDistance * std::sin(cHeading);
    pPlayer->ForcePosition(position);
    pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, cHeading);
    m_placedBeside = true;
    spdlog::info("[FastTravelService]: arrived {:.0f} units from player {}, stepped to their side at ({:.0f}, {:.0f}, {:.0f})", cDistance, m_joinedPlayerId, position.x, position.y, position.z);
}

String FastTravelService::CurrentPlaceName() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return {};

    if (TESForm* pLocation = pPlayer->GetCurrentLocation())
        if (HasName(pLocation->GetName()))
            return pLocation->GetName();
    if (TESObjectCELL* pCell = pPlayer->GetParentCellEx())
        if (HasName(pCell->GetName()))
            return pCell->GetName();
    if (TESWorldSpace* pWorldSpace = pPlayer->GetWorldSpace())
        if (HasName(pWorldSpace->GetName()))
            return pWorldSpace->GetName();
    return {};
}
