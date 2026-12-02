#pragma once

#include <Events/EventDispatcher.h>
#include <Games/Events.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyFastTravel;

/**
 * @brief Group fast travel: when a party member fast travels from the map, the others are asked whether they want to
 * join them.
 *
 * The local player's side: the game's fast travel end event (sent once the trip from the map is over, not for doors
 * or coc) is reported to the server with the name of the place, and the server tells the rest of the party. When
 * another party member travels, the overlay shows "<name> fast traveled to <place>. Join them?" (and the HUD says
 * so, for when the overlay is closed); Join, or Y in game, takes us to them through the overlay's usual "teleport to
 * player" request (the server only sends the news once the traveler's position stream shows them at the new place,
 * so the teleport goes there), and we step to their side; Decline, or N, drops it. The offer lapses after a minute.
 * Joining is refused in combat and on a horse; the offer stays open meanwhile. The overlay's popup follows the offer:
 * it closes when the offer does, however it was answered.
 */
struct FastTravelService final : BSTEventSink<TESFastTravelEndEvent>
{
    FastTravelService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~FastTravelService() noexcept override;

    TP_NOCOPYMOVE(FastTravelService);

    // Called from the overlay (or the Y / N keys), on the game thread.
    void Join(uint32_t aPlayerId) noexcept;
    void Decline(uint32_t aPlayerId) noexcept;

    // The player whose offer is pending, 0 if none.
    [[nodiscard]] uint32_t GetPendingPlayerId() const noexcept { return m_pending.PlayerId; }

    BSTEventResult OnEvent(const TESFastTravelEndEvent*, const EventDispatcher<TESFastTravelEndEvent>*) override;

private:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotifyFastTravel(const NotifyFastTravel& acMessage) noexcept;

    void Close(const char* acpReason) noexcept;
    // Once our copy of the player we joined is loaded around us, stand beside them instead of on their spot.
    void PlaceBesideJoined() noexcept;
    // Where the local player is, as the game names it: the location, else the cell, else the worldspace.
    [[nodiscard]] static String CurrentPlaceName() noexcept;

    struct Offer
    {
        uint32_t PlayerId{};
        String Name{};
        String Destination{};
        std::chrono::steady_clock::time_point Expiry{};
    };

    World& m_world;
    TransportService& m_transport;

    Offer m_pending{};
    bool m_joinWasDown{};
    bool m_declineWasDown{};
    // After a join: step beside the player we joined, then report where we ended up.
    uint32_t m_joinedPlayerId{};
    bool m_placedBeside{};
    std::chrono::steady_clock::time_point m_joinTime{};
    std::chrono::steady_clock::time_point m_joinCheck{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;
};
