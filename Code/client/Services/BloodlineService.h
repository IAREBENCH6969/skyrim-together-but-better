#pragma once

#include <Structs/BloodlineTypes.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyBloodline;
struct Actor;

/**
 * @brief The local player's side of sharing vampirism and lycanthropy with other players.
 *
 * Works out what the local player is (nothing, a vampire, a Vampire Lord or a werewolf) and reports it, so the
 * overlay can offer the right request next to each player. A player asks another one for their bite or blood; the
 * other player has to accept in their overlay; then this client gives the asking player the curse:
 *
 * - a vampire's bite: Sanguinare Vampiris, which turns them into a vampire after three days, as in the base game;
 * - a Vampire Lord's bite: the Vampire Lord power for a vampire; anyone else catches Sanguinare Vampiris first and
 *   gets the power once they've turned (if it happens in this session);
 * - a werewolf's blood: Beast Form.
 */
struct BloodlineService
{
    BloodlineService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~BloodlineService() noexcept = default;

    TP_NOCOPYMOVE(BloodlineService);

    // Called from the overlay, on the game thread.
    void Ask(uint32_t aPlayerId, BloodGift aGift) noexcept;
    void Accept(uint32_t aAskerId) noexcept;
    void Decline(uint32_t aAskerId) noexcept;
    void Cancel() noexcept;

    [[nodiscard]] Bloodline GetLocalBloodline() const noexcept { return m_localBloodline; }
    [[nodiscard]] Bloodline GetBloodline(uint32_t aPlayerId) const noexcept;

    // What the local player is right now, read from the game.
    [[nodiscard]] static Bloodline DetectLocalBloodline() noexcept;
    // Whether the local player is transformed right now.
    [[nodiscard]] static BloodForm DetectLocalForm() noexcept;

private:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotifyBloodline(const NotifyBloodline& acMessage) noexcept;

    void ApplyGift(uint32_t aGiverId, BloodGift aGift) noexcept;
    void SendDecline(uint32_t aAskerId, BloodlineCloseReason aReason) noexcept;
    // Everyone plays the bite or blood animation on their own copies of the giver and the asker.
    void PlayFeedAnimation(uint32_t aGiverId, uint32_t aAskerId, BloodGift aGift, BloodForm aGiverForm) noexcept;
    void PlayPendingIdles() noexcept;
    void UpdatePairedIdle() noexcept;
    // The local player or our copy of that player, wherever they are.
    Actor* ActorOf(uint32_t aPlayerId) const noexcept;
    // Our copy of that player, if they're in the same cell and close enough for a bite.
    Actor* NearbyCopyOf(uint32_t aPlayerId) const noexcept;
    String NameOf(uint32_t aPlayerId) const noexcept;

    World& m_world;
    TransportService& m_transport;

    Bloodline m_localBloodline{Bloodline::None};
    bool m_reported{};
    std::chrono::steady_clock::time_point m_nextCheck{};
    std::chrono::steady_clock::time_point m_nextReport{};
    // A Vampire Lord bit us before we were a vampire: once Sanguinare Vampiris has turned us, we get the power.
    bool m_lordBloodlinePending{};
    TiltedPhoques::Map<uint32_t, Bloodline> m_players;
    // Who asked us, and for what (an Accept from the overlay is checked against it).
    TiltedPhoques::Map<uint32_t, BloodGift> m_askedBy;
    // Idles of the bite or blood animation still to play: the receiver reacts a moment later, looping idles are ended.
    struct PendingIdle
    {
        uint32_t PlayerId;
        uint32_t IdleId;
        std::chrono::steady_clock::time_point Due;
        bool EndAfter; // the idle loops: play IdleForceDefaultState after a while
    };
    Vector<PendingIdle> m_pendingIdles;
    // The paired idle playing between two players, if any.
    uint32_t m_pairedGiver{};
    uint32_t m_pairedAsker{};
    std::chrono::steady_clock::time_point m_pairedStart{};
    // The clip's length plus a margin: by then it's over, whatever the graph says.
    std::chrono::milliseconds m_pairedLength{};
    // The target is left in the paired state at the end (the Vampire Lord's bite): send it out with PairEnd.
    bool m_pairedNeedsPairEnd{};
    // Where the receiver was placed for the paired idle; our copy of a remote receiver is held there.
    NiPoint3 m_pairedAskerPosition{};
    std::chrono::steady_clock::time_point m_nextPairedCheck{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;
};
