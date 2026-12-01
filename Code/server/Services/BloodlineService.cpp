#include <Services/BloodlineService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/BloodlineRequest.h>
#include <Messages/NotifyBloodline.h>

namespace
{
// How long the asked player has to answer.
constexpr uint64_t kRequestLifetimeMs = 60000;
} // namespace

BloodlineService::BloodlineService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&BloodlineService::OnUpdate>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&BloodlineService::OnPlayerLeave>(this))
    , m_requestConnection(aDispatcher.sink<PacketEvent<BloodlineRequest>>().connect<&BloodlineService::OnBloodlineRequest>(this))
{
}

void BloodlineService::OnUpdate(const UpdateEvent&) noexcept
{
    if (m_requests.empty())
        return;

    const auto cTick = GameServer::Get()->GetTick();
    for (auto itor = m_requests.begin(); itor != m_requests.end();)
    {
        if (itor->second.ExpiryTick < cTick)
        {
            Send(itor->first, BloodlineEvent::Closed, itor->second.GiverId, itor->second.Gift, BloodlineCloseReason::Expired);
            Send(itor->second.GiverId, BloodlineEvent::Closed, itor->first, itor->second.Gift, BloodlineCloseReason::Expired);
            itor = m_requests.erase(itor);
        }
        else
            ++itor;
    }
}

void BloodlineService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cId = acEvent.pPlayer->GetId();

    for (auto itor = m_requests.begin(); itor != m_requests.end();)
    {
        if (itor->first == cId || itor->second.GiverId == cId)
        {
            const uint32_t cOther = itor->first == cId ? itor->second.GiverId : itor->first;
            Send(cOther, BloodlineEvent::Closed, cId, itor->second.Gift, BloodlineCloseReason::Disconnected);
            itor = m_requests.erase(itor);
        }
        else
            ++itor;
    }

    m_states.erase(cId);
}

void BloodlineService::OnBloodlineRequest(const PacketEvent<BloodlineRequest>& acPacket) noexcept
{
    const auto& message = acPacket.Packet;
    const uint32_t cId = acPacket.pPlayer->GetId();

    switch (message.Action)
    {
    case BloodlineAction::Report: Report(cId, message.State); break;
    case BloodlineAction::Ask: Ask(cId, message.PlayerId, message.Gift); break;
    case BloodlineAction::Accept: Accept(cId, message.PlayerId, message.Form); break;
    case BloodlineAction::Decline: Decline(cId, message.PlayerId, message.Reason); break;
    case BloodlineAction::Cancel: Cancel(cId); break;
    default: spdlog::warn("[BloodlineService]: unknown action {} from {}", static_cast<int>(message.Action), cId); break;
    }
}

void BloodlineService::Report(uint32_t aPlayerId, Bloodline aState) noexcept
{
    if (aState >= Bloodline::Count)
        return;

    auto itor = m_states.find(aPlayerId);
    const bool cFirstReport = itor == m_states.end();
    if (!cFirstReport && itor->second == aState)
        return;

    m_states[aPlayerId] = aState;
    spdlog::info("[BloodlineService]: player {} is now bloodline {}", aPlayerId, static_cast<int>(aState));

    // Everyone else learns the new state; a player reporting for the first time learns everyone's.
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const uint32_t cOtherId = pPlayer->GetId();
        if (cOtherId == aPlayerId)
            continue;
        Send(cOtherId, BloodlineEvent::State, aPlayerId, BloodGift::VampireBite, BloodlineCloseReason::Completed, aState);
        if (cFirstReport)
            Send(aPlayerId, BloodlineEvent::State, cOtherId, BloodGift::VampireBite, BloodlineCloseReason::Completed, StateOf(cOtherId));
    }
}

void BloodlineService::Ask(uint32_t aAskerId, uint32_t aGiverId, BloodGift aGift) noexcept
{
    if (aGift >= BloodGift::Count || aAskerId == aGiverId || !m_world.GetPlayerManager().GetById(aGiverId))
        return;

    if (!CanGiveBloodGift(StateOf(aGiverId), aGift) || !CanReceiveBloodGift(StateOf(aAskerId), aGift))
    {
        Send(aAskerId, BloodlineEvent::Closed, aGiverId, aGift, BloodlineCloseReason::NotEligible);
        return;
    }

    // One request per asker; a new one replaces the old. Asking the same thing again doesn't pile up popups.
    if (auto itor = m_requests.find(aAskerId); itor != m_requests.end())
    {
        if (itor->second.GiverId == aGiverId && itor->second.Gift == aGift)
            return;
        Send(itor->second.GiverId, BloodlineEvent::Closed, aAskerId, itor->second.Gift, BloodlineCloseReason::Cancelled);
    }

    m_requests[aAskerId] = {aGiverId, aGift, GameServer::Get()->GetTick() + kRequestLifetimeMs};

    spdlog::info("[BloodlineService]: player {} asks player {} for gift {}", aAskerId, aGiverId, static_cast<int>(aGift));
    Send(aGiverId, BloodlineEvent::Asked, aAskerId, aGift);
}

void BloodlineService::Accept(uint32_t aGiverId, uint32_t aAskerId, BloodForm aGiverForm) noexcept
{
    auto itor = m_requests.find(aAskerId);
    if (itor == m_requests.end() || itor->second.GiverId != aGiverId)
        return;

    const BloodGift cGift = itor->second.Gift;
    m_requests.erase(itor);

    if (!m_world.GetPlayerManager().GetById(aAskerId))
        return;

    // Either side may have changed since the request (cured, turned by someone else...).
    if (!CanGiveBloodGift(StateOf(aGiverId), cGift) || !CanReceiveBloodGift(StateOf(aAskerId), cGift))
    {
        Send(aAskerId, BloodlineEvent::Closed, aGiverId, cGift, BloodlineCloseReason::NotEligible);
        Send(aGiverId, BloodlineEvent::Closed, aAskerId, cGift, BloodlineCloseReason::NotEligible);
        return;
    }

    spdlog::info("[BloodlineService]: player {} gives gift {} to player {}", aGiverId, static_cast<int>(cGift), aAskerId);

    // Everyone plays the bite or blood animation on their own copies of the two players. Sent first so the
    // animation starts as the gift lands.
    NotifyBloodline feed;
    feed.Event = BloodlineEvent::Feed;
    feed.PlayerId = aGiverId;
    feed.TargetId = aAskerId;
    feed.Gift = cGift;
    feed.Form = aGiverForm < BloodForm::Count ? aGiverForm : BloodForm::Mortal;
    for (Player* pPlayer : m_world.GetPlayerManager())
        pPlayer->Send(feed);

    Send(aAskerId, BloodlineEvent::Granted, aGiverId, cGift);
    Send(aGiverId, BloodlineEvent::Closed, aAskerId, cGift, BloodlineCloseReason::Completed);
}

void BloodlineService::Decline(uint32_t aGiverId, uint32_t aAskerId, BloodlineCloseReason aReason) noexcept
{
    auto itor = m_requests.find(aAskerId);
    if (itor == m_requests.end() || itor->second.GiverId != aGiverId)
        return;

    const BloodGift cGift = itor->second.Gift;
    m_requests.erase(itor);

    // Only reasons a giver can have; anything else reads as a plain "no".
    if (aReason != BloodlineCloseReason::TooFar && aReason != BloodlineCloseReason::NotEligible)
        aReason = BloodlineCloseReason::Declined;
    Send(aAskerId, BloodlineEvent::Closed, aGiverId, cGift, aReason);
}

void BloodlineService::Cancel(uint32_t aAskerId) noexcept
{
    auto itor = m_requests.find(aAskerId);
    if (itor == m_requests.end())
        return;

    Send(itor->second.GiverId, BloodlineEvent::Closed, aAskerId, itor->second.Gift, BloodlineCloseReason::Cancelled);
    m_requests.erase(itor);
}

Bloodline BloodlineService::StateOf(uint32_t aPlayerId) const noexcept
{
    auto itor = m_states.find(aPlayerId);
    return itor != m_states.end() ? itor->second : Bloodline::None;
}

void BloodlineService::Send(uint32_t aPlayerId, BloodlineEvent aEvent, uint32_t aOtherId, BloodGift aGift, BloodlineCloseReason aReason, Bloodline aState) const noexcept
{
    Player* pPlayer = m_world.GetPlayerManager().GetById(aPlayerId);
    if (!pPlayer)
        return;

    NotifyBloodline notify;
    notify.Event = aEvent;
    notify.PlayerId = aOtherId;
    notify.Gift = aGift;
    notify.Reason = aReason;
    notify.State = aState;
    pPlayer->Send(notify);
}
