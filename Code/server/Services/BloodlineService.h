#pragma once

#include <Events/PacketEvent.h>
#include <Structs/BloodlineTypes.h>

struct World;
struct UpdateEvent;
struct PlayerLeaveEvent;
struct BloodlineRequest;

/**
 * @brief Players sharing vampirism and lycanthropy: a vampire's bite, a Vampire Lord's bite, a werewolf's blood.
 *
 * Keeps each player's bloodline as their client reports it and shares it with everyone (the overlay only offers what
 * a player can actually give), and relays requests: the player who wants the curse asks, the other player accepts or
 * declines. Both sides have to agree, and the server checks the bloodlines again before telling the asking player's
 * client to apply the gift. See BloodlineTypes.h.
 */
struct BloodlineService
{
    BloodlineService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~BloodlineService() noexcept = default;

    TP_NOCOPYMOVE(BloodlineService);

private:
    struct PendingRequest
    {
        uint32_t GiverId{};
        BloodGift Gift{};
        uint64_t ExpiryTick{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnBloodlineRequest(const PacketEvent<BloodlineRequest>& acPacket) noexcept;

    void Report(uint32_t aPlayerId, Bloodline aState) noexcept;
    void Ask(uint32_t aAskerId, uint32_t aGiverId, BloodGift aGift) noexcept;
    void Accept(uint32_t aGiverId, uint32_t aAskerId, BloodForm aGiverForm) noexcept;
    void Decline(uint32_t aGiverId, uint32_t aAskerId, BloodlineCloseReason aReason) noexcept;
    void Cancel(uint32_t aAskerId) noexcept;

    [[nodiscard]] Bloodline StateOf(uint32_t aPlayerId) const noexcept;
    void Send(uint32_t aPlayerId, BloodlineEvent aEvent, uint32_t aOtherId, BloodGift aGift = BloodGift::VampireBite, BloodlineCloseReason aReason = BloodlineCloseReason::Completed,
              Bloodline aState = Bloodline::None) const noexcept;

    World& m_world;
    Map<uint32_t, Bloodline> m_states;
    Map<uint32_t, PendingRequest> m_requests; // asker id -> request

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_requestConnection;
};
