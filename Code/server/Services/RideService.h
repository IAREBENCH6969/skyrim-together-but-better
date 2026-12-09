#pragma once

#include <Events/PacketEvent.h>
#include <Structs/RideTypes.h>

struct World;
struct PlayerLeaveEvent;
struct PlayerEnterWorldEvent;
struct CharacterRemoveEvent;
struct RideRequest;
struct RequestDeathStateChange;

/**
 * @brief Two players on one horse: the player who got on first drives, a second player sits behind them.
 *
 * Driving: a client claims the reins of a horse before its player gets on (RideAction::Claim, or a MountRequest when the
 * game put them on a horse some other way, see MayMount). The first claim wins; a later one from another player is told
 * who won (ClaimLost) and that client puts its player on behind the winner instead. The claim ends when the driver gets
 * off (Release), leaves the game, or the horse dies or is gone.
 *
 * Passengers: a second player asks to board a horse; the server checks the horse is a mount, it has a driver (the claim,
 * else the horse's owner, see Board) and the seat behind them is free, then tells every client, so each one seats its own
 * copy of the passenger behind the driver. The passenger's client says when they get off; the server ends the ride itself
 * when the driver gets off, either player leaves the game, or the horse dies or leaves the world. See RideTypes.h.
 */
struct RideService
{
    RideService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~RideService() noexcept = default;

    TP_NOCOPYMOVE(RideService);

    // From CharacterService's MountRequest: the game put apRider's character on that horse. True when they may drive it
    // (they hold its claim, or nobody does and they now do); false when another player drives it, and apRider was told so
    // (ClaimLost), so that their client takes them off and puts them on behind the driver.
    bool MayMount(Player* apRider, uint32_t aMountId) noexcept;

private:
    struct Seat
    {
        uint32_t MountId{};
        uint32_t DriverId{};
    };

    void OnRideRequest(const PacketEvent<RideRequest>& acPacket) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnPlayerEnterWorld(const PlayerEnterWorldEvent& acEvent) noexcept;
    void OnCharacterRemove(const CharacterRemoveEvent& acEvent) noexcept;
    void OnDeathStateChange(const PacketEvent<RequestDeathStateChange>& acPacket) noexcept;

    void Board(Player* apPassenger, uint32_t aMountId) noexcept;
    void Leave(uint32_t aPassengerId, RideReason aReason) noexcept;
    void Claim(Player* apPlayer, uint32_t aMountId) noexcept;
    // Ends that horse's claim, and the ride of whoever sits behind its driver.
    void Release(uint32_t aMountId, RideReason aReason) noexcept;
    // The horse's claim if someone holds it (0 if not).
    [[nodiscard]] uint32_t DriverOf(uint32_t aMountId) const noexcept;
    // Whether that entity is a horse the server knows of, in reach of that player (Refused's reason otherwise).
    [[nodiscard]] RideReason CheckMount(Player* apPlayer, uint32_t aMountId) const noexcept;
    void Refuse(Player* apPassenger, uint32_t aMountId, RideReason aReason) const noexcept;
    void SendClaimResult(Player* apPlayer, RideEvent aEvent, uint32_t aMountId, uint32_t aDriverId) const noexcept;
    void Broadcast(RideEvent aEvent, uint32_t aPassengerId, const Seat& acSeat, RideReason aReason) noexcept;

    World& m_world;
    Map<uint32_t, Seat> m_seats;       // passenger player id -> the horse they sit on
    Map<uint32_t, uint32_t> m_drivers; // horse server id -> the player id who holds its reins

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_playerEnterWorldConnection;
    entt::scoped_connection m_characterRemoveConnection;
    entt::scoped_connection m_deathStateConnection;
};
