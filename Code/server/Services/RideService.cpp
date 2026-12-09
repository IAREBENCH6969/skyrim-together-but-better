#include <Services/RideService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/PlayerEnterWorldEvent.h>
#include <Events/PlayerLeaveEvent.h>

#include <Messages/NotifyRide.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RideRequest.h>

RideService::RideService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_requestConnection(aDispatcher.sink<PacketEvent<RideRequest>>().connect<&RideService::OnRideRequest>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&RideService::OnPlayerLeave>(this))
    , m_playerEnterWorldConnection(aDispatcher.sink<PlayerEnterWorldEvent>().connect<&RideService::OnPlayerEnterWorld>(this))
    , m_characterRemoveConnection(aDispatcher.sink<CharacterRemoveEvent>().connect<&RideService::OnCharacterRemove>(this))
    , m_deathStateConnection(aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&RideService::OnDeathStateChange>(this))
{
}

void RideService::OnRideRequest(const PacketEvent<RideRequest>& acPacket) noexcept
{
    const auto& message = acPacket.Packet;
    Player* pPlayer = acPacket.pPlayer;

    switch (message.Action)
    {
    case RideAction::Board: Board(pPlayer, message.MountId); break;
    case RideAction::Leave: Leave(pPlayer->GetId(), RideReason::None); break;
    case RideAction::Claim: Claim(pPlayer, message.MountId); break;
    case RideAction::Release:
        // Only the driver lets go of the reins.
        if (DriverOf(message.MountId) == pPlayer->GetId())
            Release(message.MountId, RideReason::DriverGotOff);
        break;
    default: spdlog::warn("[RideService]: unknown action {} from {}", static_cast<int>(message.Action), pPlayer->GetId()); break;
    }
}

RideReason RideService::CheckMount(Player* apPlayer, uint32_t aMountId) const noexcept
{
    const auto cMountEntity = static_cast<entt::entity>(aMountId);
    if (!m_world.valid(cMountEntity))
        return RideReason::NotAMount;

    const auto* pCharacter = m_world.try_get<CharacterComponent>(cMountEntity);
    const auto* pOwner = m_world.try_get<OwnerComponent>(cMountEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(cMountEntity);
    if (!pCharacter || !pOwner || !pCell || !pCharacter->IsMount())
        return RideReason::NotAMount;
    if (pCharacter->IsDead())
        return RideReason::MountDied;
    if (!apPlayer->GetCellComponent().IsInRange(*pCell, false))
        return RideReason::TooFar;
    return RideReason::None;
}

uint32_t RideService::DriverOf(uint32_t aMountId) const noexcept
{
    auto itor = m_drivers.find(aMountId);
    return itor != m_drivers.end() ? itor->second : 0;
}

void RideService::Claim(Player* apPlayer, uint32_t aMountId) noexcept
{
    const uint32_t cPlayerId = apPlayer->GetId();

    if (const RideReason cReason = CheckMount(apPlayer, aMountId); cReason != RideReason::None)
    {
        Refuse(apPlayer, aMountId, cReason);
        return;
    }
    // Sitting behind someone: no getting on a horse of their own meanwhile.
    if (m_seats.contains(cPlayerId))
    {
        Refuse(apPlayer, aMountId, RideReason::AlreadyRiding);
        return;
    }

    const uint32_t cDriverId = DriverOf(aMountId);
    if (cDriverId != 0 && cDriverId != cPlayerId)
    {
        spdlog::info("[RideService]: player {} tried to take horse {:X}, but player {} has its reins: they get on behind", cPlayerId, aMountId, cDriverId);
        SendClaimResult(apPlayer, RideEvent::ClaimLost, aMountId, cDriverId);
        return;
    }

    if (cDriverId == 0)
    {
        // Someone who held another horse's reins left that horse for this one.
        Vector<uint32_t> previous;
        for (const auto& [mountId, driverId] : m_drivers)
        {
            if (driverId == cPlayerId)
                previous.push_back(mountId);
        }
        for (uint32_t mountId : previous)
            Release(mountId, RideReason::DriverGotOff);

        m_drivers[aMountId] = cPlayerId;
        spdlog::info("[RideService]: player {} has the reins of horse {:X}", cPlayerId, aMountId);
    }
    SendClaimResult(apPlayer, RideEvent::ClaimGranted, aMountId, cPlayerId);
}

bool RideService::MayMount(Player* apRider, uint32_t aMountId) noexcept
{
    const uint32_t cPlayerId = apRider->GetId();
    const uint32_t cDriverId = DriverOf(aMountId);
    if (cDriverId == cPlayerId)
        return true;
    if (cDriverId != 0)
    {
        spdlog::info("[RideService]: player {} got on horse {:X}, but player {} has its reins: they get off and on behind", cPlayerId, aMountId, cDriverId);
        SendClaimResult(apRider, RideEvent::ClaimLost, aMountId, cDriverId);
        return false;
    }
    // Got on without asking first (a script, a console command): first come, first served all the same.
    Claim(apRider, aMountId);
    return DriverOf(aMountId) == cPlayerId;
}

void RideService::Release(uint32_t aMountId, RideReason aReason) noexcept
{
    auto itor = m_drivers.find(aMountId);
    if (itor != m_drivers.end())
    {
        spdlog::info("[RideService]: player {} let go of the reins of horse {:X} (reason {})", itor->second, aMountId, static_cast<int>(aReason));
        m_drivers.erase(itor);
    }

    Vector<uint32_t> passengers;
    for (const auto& [passengerId, seat] : m_seats)
    {
        if (seat.MountId == aMountId)
            passengers.push_back(passengerId);
    }
    for (uint32_t passengerId : passengers)
        Leave(passengerId, aReason);
}

void RideService::Board(Player* apPassenger, uint32_t aMountId) noexcept
{
    const uint32_t cPassengerId = apPassenger->GetId();

    if (m_seats.contains(cPassengerId))
    {
        Refuse(apPassenger, aMountId, RideReason::AlreadyRiding);
        return;
    }

    if (const RideReason cReason = CheckMount(apPassenger, aMountId); cReason != RideReason::None)
    {
        Refuse(apPassenger, aMountId, cReason);
        return;
    }

    // Whoever holds the reins; a horse nobody claimed (got on before the claims, say) is driven by its owner: mounting
    // hands the horse to the rider's client.
    Player* pDriver = nullptr;
    if (const uint32_t cDriverId = DriverOf(aMountId); cDriverId != 0)
        pDriver = m_world.GetPlayerManager().GetById(cDriverId);
    else if (const auto* pOwner = m_world.try_get<OwnerComponent>(static_cast<entt::entity>(aMountId)))
        pDriver = pOwner->GetOwner();
    if (!pDriver || pDriver == apPassenger)
    {
        Refuse(apPassenger, aMountId, RideReason::NoDriver);
        return;
    }

    for (const auto& [mountId, driverId] : m_drivers)
    {
        // Driving a horse of their own.
        if (driverId == cPassengerId)
        {
            Refuse(apPassenger, aMountId, RideReason::AlreadyRiding);
            return;
        }
    }

    for (const auto& [passengerId, seat] : m_seats)
    {
        // One seat behind the driver; and the driver can't be someone else's passenger.
        if (seat.MountId == aMountId || passengerId == pDriver->GetId())
        {
            Refuse(apPassenger, aMountId, RideReason::SeatTaken);
            return;
        }
        // Someone sits behind the asking player: they're driving, not boarding.
        if (seat.DriverId == cPassengerId)
        {
            Refuse(apPassenger, aMountId, RideReason::AlreadyRiding);
            return;
        }
    }

    const Seat cSeat{aMountId, pDriver->GetId()};
    m_seats[cPassengerId] = cSeat;

    spdlog::info("[RideService]: player {} sits behind player {} on horse {:X}", cPassengerId, cSeat.DriverId, aMountId);
    Broadcast(RideEvent::Boarded, cPassengerId, cSeat, RideReason::None);
}

void RideService::Leave(uint32_t aPassengerId, RideReason aReason) noexcept
{
    auto itor = m_seats.find(aPassengerId);
    if (itor == m_seats.end())
        return;

    const Seat cSeat = itor->second;
    m_seats.erase(itor);

    spdlog::info("[RideService]: player {} got off horse {:X} (reason {})", aPassengerId, cSeat.MountId, static_cast<int>(aReason));
    Broadcast(RideEvent::Left, aPassengerId, cSeat, aReason);
}

void RideService::Refuse(Player* apPassenger, uint32_t aMountId, RideReason aReason) const noexcept
{
    spdlog::debug("[RideService]: refused player {} horse {:X} (reason {})", apPassenger->GetId(), aMountId, static_cast<int>(aReason));

    NotifyRide notify;
    notify.Event = RideEvent::Refused;
    notify.PassengerId = apPassenger->GetId();
    notify.MountId = aMountId;
    notify.Reason = aReason;
    apPassenger->Send(notify);
}

void RideService::SendClaimResult(Player* apPlayer, RideEvent aEvent, uint32_t aMountId, uint32_t aDriverId) const noexcept
{
    NotifyRide notify;
    notify.Event = aEvent;
    notify.PassengerId = apPlayer->GetId();
    notify.DriverId = aDriverId;
    notify.MountId = aMountId;
    apPlayer->Send(notify);
}

void RideService::Broadcast(RideEvent aEvent, uint32_t aPassengerId, const Seat& acSeat, RideReason aReason) noexcept
{
    NotifyRide notify;
    notify.Event = aEvent;
    notify.PassengerId = aPassengerId;
    notify.DriverId = acSeat.DriverId;
    notify.MountId = acSeat.MountId;
    notify.Reason = aReason;

    // Everyone, so a client that loads the horse later already knows who sits on it.
    for (Player* pPlayer : m_world.GetPlayerManager())
        pPlayer->Send(notify);
}

void RideService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cId = acEvent.pPlayer->GetId();

    Vector<uint32_t> mounts;
    for (const auto& [mountId, driverId] : m_drivers)
    {
        if (driverId == cId)
            mounts.push_back(mountId);
    }
    for (uint32_t mountId : mounts)
        Release(mountId, RideReason::PlayerLeft);

    Vector<uint32_t> passengers;
    for (const auto& [passengerId, seat] : m_seats)
    {
        if (passengerId == cId || seat.DriverId == cId)
            passengers.push_back(passengerId);
    }
    for (uint32_t passengerId : passengers)
        Leave(passengerId, RideReason::PlayerLeft);
}

void RideService::OnPlayerEnterWorld(const PlayerEnterWorldEvent& acEvent) noexcept
{
    // A player who just joined learns who already sits behind whom.
    Player* pPlayer = m_world.GetPlayerManager().GetById(acEvent.pPlayer->GetId());
    if (!pPlayer)
        return;

    for (const auto& [passengerId, seat] : m_seats)
    {
        NotifyRide notify;
        notify.Event = RideEvent::Boarded;
        notify.PassengerId = passengerId;
        notify.DriverId = seat.DriverId;
        notify.MountId = seat.MountId;
        pPlayer->Send(notify);
    }
}

void RideService::OnCharacterRemove(const CharacterRemoveEvent& acEvent) noexcept
{
    Release(acEvent.ServerId, RideReason::MountGone);
}

void RideService::OnDeathStateChange(const PacketEvent<RequestDeathStateChange>& acPacket) noexcept
{
    const auto& message = acPacket.Packet;
    if (!message.IsDead)
        return;
    // From the horse's owner only (as ActorValueService takes it).
    const auto* pOwner = m_world.try_get<OwnerComponent>(static_cast<entt::entity>(message.Id));
    if (!pOwner || !pOwner->IsCurrentOwner(acPacket.pPlayer, message.OwnershipEpoch))
        return;
    if (DriverOf(message.Id) == 0 && std::none_of(m_seats.begin(), m_seats.end(), [&message](const auto& acSeat) { return acSeat.second.MountId == message.Id; }))
        return;
    Release(message.Id, RideReason::MountDied);
}
