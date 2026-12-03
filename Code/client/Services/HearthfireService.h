#pragma once

#include <Structs/HearthfireTypes.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct NotifyHearthfire;
struct TESObjectREFR;

/**
 * @brief Hearthfire co-op: players see the homesteads other players built, and can walk into them.
 *
 * A Hearthfire house (Lakeview Manor, Windstad Manor, Heljarchen Hall) is built by switching on pieces the game
 * already has in place: about 670 persistent references per house (walls, roofs, rooms, furniture, the enable
 * markers of everything else). Their list is in HearthfireData.h, read from HearthFires.esm.
 *
 * Owners (their game shows the land as bought: the house's site marker is on, or they carry the deed) send which
 * pieces are on whenever that changes. The server sends everyone the house of its first owner. A player who doesn't
 * own that house sees it: we switch their game's pieces on and off to match, and remember how they were so they go
 * back when we disconnect or the owner gives the house up. Nothing of it is meant to end up in a save. A house the
 * local player owns too stays theirs. Another player's drafting table and workbenches can't be used.
 */
struct HearthfireService
{
    static constexpr uint8_t kHouseCount = 3;

    HearthfireService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~HearthfireService() noexcept = default;

    TP_NOCOPYMOVE(HearthfireService);

    // From the activate hook: true (and a message) when this is a building tool of a house we only show.
    [[nodiscard]] bool BlockActivation(TESObjectREFR* apRef) noexcept;

private:
    struct House
    {
        bool Owned{};
        bool Reported{};                   // the server knows whether we own it
        Vector<uint32_t> Sent{};           // what we sent as ours
        bool HasShown{};                   // the server sent another player's house
        String ShownOwner{};
        TiltedPhoques::Set<uint32_t> Shown{}; // base ids that are on in it
        Map<uint32_t, bool> Changed{};     // form id -> was it disabled before we changed it
        // Right after we put the house back, the site marker's flag may not say so yet: until then, what it was.
        std::chrono::steady_clock::time_point SiteSettles{};
        bool SiteWasDisabled{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnConnected(const ConnectedEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotify(const NotifyHearthfire& acMessage) noexcept;

    [[nodiscard]] bool Resolve() noexcept;
    [[nodiscard]] bool IsOwned(uint8_t aHouse) noexcept;
    [[nodiscard]] Vector<uint32_t> ReadBuilt(uint8_t aHouse) const noexcept;
    void Show(uint8_t aHouse) noexcept;
    // Puts back what we changed; with aKeepSite the site marker stays on (the player just bought the land).
    void Restore(uint8_t aHouse, bool aKeepSite = false) noexcept;
    void RestoreAll() noexcept;

    World& m_world;
    TransportService& m_transport;

    const struct Mod* m_pMod{};      // HearthFires.esm, null until found
    bool m_missing{};                // HearthFires.esm isn't loaded
    bool m_helloSent{};
    House m_houses[kHouseCount];
    std::chrono::steady_clock::time_point m_nextScan{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;
};
