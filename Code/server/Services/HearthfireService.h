#pragma once

#include <Events/PacketEvent.h>
#include <Messages/NotifyHearthfire.h>

struct World;
struct PlayerLeaveEvent;
struct HearthfireRequest;

/**
 * @brief Hearthfire co-op: everyone sees the homesteads other players built.
 *
 * Each house (Lakeview Manor, Windstad Manor, Heljarchen Hall) can have owners: players whose game says they bought
 * the land. The first one to tell us is the house's shown owner, and every other player sees the house as that owner
 * built it; when they stop owning it, the next owner's house is shown. Owners' houses are kept in
 * hearthfire_houses.bin next to the server, so they're there for players who join later or after a restart.
 */
struct HearthfireService
{
    static constexpr uint8_t kHouseCount = 3;

    HearthfireService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~HearthfireService() noexcept = default;

    TP_NOCOPYMOVE(HearthfireService);

private:
    struct Owner
    {
        String Name{};
        Vector<uint32_t> Built{};
    };

    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnRequest(const PacketEvent<HearthfireRequest>& acPacket) noexcept;

    // What players see of a house: its first owner's house, or nothing.
    [[nodiscard]] NotifyHearthfire ShownHouse(uint8_t aHouse) const noexcept;
    void Broadcast(const NotifyHearthfire& acNotify) const noexcept;

    void Load() noexcept;
    void Save() const noexcept;

    World& m_world;
    Vector<Owner> m_houses[kHouseCount];       // owners in the order they told us
    TiltedPhoques::Set<uint32_t> m_players;    // players who said Hello

    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_requestConnection;
};
