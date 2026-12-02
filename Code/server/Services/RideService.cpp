#include <Services/RideService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/PlayerEnterWorldEvent.h>
#include <Events/PlayerLeaveEvent.h>

#include <Messages/NotifyRide.h>
#include <Messages/RideRequest.h>

RideService::RideService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_requestConnection(aDispatcher.sink<PacketEvent<RideRequest>>().connect<&RideService::OnRideRequest>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&RideService::OnPlayerLeave>(this))
    , m_playerEnterWorldConnection(aDispatcher.sink<PlayerEnterWorldEvent>().connect<&RideService::OnPlayerEnterWorld>(this))
    , m_characterRemoveConnection(aDispatcher.sink<CharacterRemoveEvent>().connect<&RideService::OnCharacterRemove>(this))
{
}

void RideService::OnRideRequest(const PacketEvent<RideRequest>& acPacket) noexcept
{
    const auto& message = acPacket.Packet;

    switch (message.Action)
    {
    case RideAction::Board: Board(acPacket.pPlayer, message.MountId); break;
    case RideAction::Leave: Leave(acPacket.pPlayer->GetId(), RideReason::None); break;
    default: spdlog::warn("[RideService]: unknown action {} from {}", static_cast<int>(message.Action), acPacket.pPlayer->GetId()); break;
    }
}

void RideService::Board(Player* apPassenger, uint32_t aMountId) noexcept
{
    const uint32_t cPassengerId = apPassenger->GetId();

    if (m_seats.contains(cPassengerId))
    {
        Refuse(apPassenger, aMountId, RideReason::AlreadyRiding);
        return;
    }

    const auto cMountEntity = static_cast<entt::entity>(aMountId);
    if (!m_world.valid(cMountEntity))
    {
        Refuse(apPassenger, aMountId, RideReason::NotAMount);
        return;
    }

    const auto* pCharacter = m_world.try_get<CharacterComponent>(cMountEntity);
    const auto* pOwner = m_world.try_get<OwnerComponent>(cMountEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(cMountEntity);
    if (!pCharacter || !pOwner || !pCell || !pCharacter->IsMount())
    {
        Refuse(apPassenger, aMountId, RideReason::NotAMount);
        return;
    }

    // Mounting hands the horse to the rider's client, so its owner is the one riding it.
    Player* pDriver = pOwner->GetOwner();
    if (!pDriver || pDriver == apPassenger)
    {
        Refuse(apPassenger, aMountId, RideReason::NoDriver);
        return;
    }

    if (!apPassenger->GetCellComponent().IsInRange(*pCell, false))
    {
        Refuse(apPassenger, aMountId, RideReason::TooFar);
        return;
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
    spdlog::debug("[RideService]: refused player {} a seat on horse {:X} (reason {})", apPassenger->GetId(), aMountId, static_cast<int>(aReason));

    NotifyRide notify;
    notify.Event = RideEvent::Refused;
    notify.PassengerId = apPassenger->GetId();
    notify.MountId = aMountId;
    notify.Reason = aReason;
    apPassenger->Send(notify);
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
    Vector<uint32_t> passengers;
    for (const auto& [passengerId, seat] : m_seats)
    {
        if (seat.MountId == acEvent.ServerId)
            passengers.push_back(passengerId);
    }
    for (uint32_t passengerId : passengers)
        Leave(passengerId, RideReason::MountGone);
}
