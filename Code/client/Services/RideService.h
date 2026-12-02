#pragma once

#include <Structs/RideTypes.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyRide;
struct Actor;
struct TESObjectREFR;

/**
 * @brief Two players on one horse: the player who got on first steers it, a second player sits behind them.
 *
 * The driver mounts the horse the usual way. Another player presses Activate (E) next to that horse and asks the
 * server for the seat behind the driver; once the server agrees, every client seats its own copy of the passenger
 * behind the driver on its own copy of the horse, every frame, so the passenger follows the horse wherever the driver
 * takes it. The passenger sits astride in the riding pose, facing the horse's head, and plays the driver's riding
 * animation (walk, trot, gallop, sprint). Getting on, every client plays the game's own mount animation on its copy of
 * the passenger while moving them from the horse's left side onto the seat; getting off, the game's dismount animation,
 * down to the left side again. The passenger can't move, fight or sneak while seated; E again gets them off.
 * (The driver's own mount and dismount are the game's paired animations, which every client already replays on its
 * copies of the driver and the horse.)
 * The ride also ends when the driver gets off, the horse dies or unloads, or either player leaves.
 *
 * It also keeps other players' horse copies animated: see AnimateRemoteMounts.
 */
struct RideService
{
    RideService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~RideService() noexcept = default;

    TP_NOCOPYMOVE(RideService);

    // From the activation hook: the local player activated apTarget. Returns true when the ride takes the
    // activation (the game shouldn't handle it): boarding a horse another player rides, or anything while seated.
    bool HandleActivate(TESObjectREFR* apTarget) noexcept;

    [[nodiscard]] bool IsLocalPassenger() const noexcept;

    // Whether that actor is a copy of a passenger this client is holding on a horse. Its owner's movement and
    // animations aren't applied to it meanwhile; see CharacterService.
    [[nodiscard]] static bool IsSeated(uint32_t aFormId) noexcept;

    // Whether that actor is a copy of another player getting on or off a horse: the mount and dismount are paired
    // animations that move the rider themselves (up onto the saddle, down beside the horse), so the owner's streamed
    // position isn't applied meanwhile (it moves the same way, and both together throw the copy up into the air).
    [[nodiscard]] static bool IsMounting(uint32_t aFormId) noexcept;
    // From the action replay: a remote copy played that animation event.
    static void OnRemoteAction(uint32_t aFormId, const char* acpEventName) noexcept;

    // From the actor movement update (Actor.cpp, HookActorProcess, which may run off the main thread): the local
    // player sits behind another player (or is getting on or off), so the game mustn't move them (gravity, collisions
    // and their own movement variables would pull them off the seat and stop their riding animation); the ride places
    // them.
    [[nodiscard]] static bool HoldsInPlace(const Actor* apActor) noexcept;

private:
    // A flag that only changes once the new value held for a moment (a synced variable flickers for a frame now and then).
    struct SteadyFlag
    {
        bool Value{};
        bool Candidate{};
        std::chrono::steady_clock::time_point Since{};

        // Returns true when Value changed.
        bool Update(bool aValue, std::chrono::steady_clock::time_point aNow, std::chrono::steady_clock::duration aHold) noexcept
        {
            if (aValue == Value)
            {
                Candidate = Value;
                return false;
            }
            if (aValue != Candidate)
            {
                Candidate = aValue;
                Since = aNow;
                return false;
            }
            if (aNow - Since < aHold)
                return false;
            Value = aValue;
            return true;
        }
    };

    // How much an actor's skeleton moved against its root since the last frame (game units per bone, averaged):
    // tells whether its animation plays (legs moving) or it slides along frozen.
    struct PoseSample
    {
        TiltedPhoques::Vector<NiPoint3> Bones{};
        double MotionSum{};
        double Frames{};
    };

    enum class SeatPhase : uint8_t
    {
        Climbing, // getting on: climbing from beside the horse onto the seat
        Seated,
        Leaving, // getting off: from the seat down beside the horse; the seat ends once they stand there
    };

    struct Seat
    {
        uint32_t MountId{};  // server id of the horse
        uint32_t DriverId{}; // player id
        uint32_t SeatedFormId{}; // the passenger copy we hold on the horse, 0 when not seated on this client
        uint32_t SeatedMountFormId{}; // our copy of the horse, while SeatedFormId is set
        // Character controller flags we set on the passenger and the horse (to clear when they part).
        uint32_t PassengerFlagsAdded{};
        uint32_t MountFlagsAdded{};
        // The passenger's collision filter info before their body was taken out of collisions (see HoldCollisions).
        uint32_t SavedFilterInfo{};
        bool HasSavedFilterInfo{};
        bool KickPending{}; // move the body far away for one frame (see HoldCollisions)
        // Sitting astride like the driver (the rider's own horse-riding state); false: the cart bench idle instead,
        // when the passenger's behavior graph refused the riding state.
        bool RiderPose{};
        // Cart idle only: where the passenger's hips are from their feet, in the passenger's own axes (forward, right,
        // up), smoothed: that idle moves the body off the actor's position.
        NiPoint3 HipOffset{};
        bool HasHipOffset{};
        // How far the idle turns the body from the actor's heading (radians), measured from the thighs, smoothed; the
        // actor is turned the other way so that the body faces the horse's head.
        float IdleYaw{};
        bool HasIdleYaw{};
        float LastActorHeading{};
        // Riding pose: where the driver's root sits on the horse, in the horse's axes (as of the last frame drawn).
        NiPoint3 DriverLocal{};
        bool HasDriverLocal{};
        // How far the horse still moves after we placed the passenger in a frame (in the horse's axes, smoothed): our
        // update runs before the game moves a horse its client owns, so the passenger is placed that much ahead.
        NiPoint3 HorseAtUpdate{};
        float HeadingAtUpdate{};
        bool HasHorseAtUpdate{};
        NiPoint3 LateMove{};
        // Height of the pelvis above the feet once the pose settled: if the pose drops out of the seat (a hit, a load),
        // the sit event is sent again, and only then (sending it again and again restarts the pose).
        float SeatedHipHeight{};
        bool HasSeatedHipHeight{};
        std::chrono::steady_clock::time_point SeatedSince{};
        std::chrono::steady_clock::time_point PoseLostSince{};
        bool PoseLost{};
        // Locomotion events already sent to the passenger's riding pose (see SyncLocomotion).
        bool Moving{};
        SteadyFlag Sprinting{};
        // Jitter stats (logged every few seconds): the passenger's root relative to the driver's root, in the horse's
        // axes, as drawn.
        NiPoint3 LastPlaced{};
        bool HasLastPlaced{};
        double StatCount{};
        double StatSum[3]{};
        double StatSumSq[3]{};
        double StatPlaceErrorMax{};
        double StatLateMoveSum{};
        std::chrono::steady_clock::time_point LastStats{};
        std::chrono::steady_clock::time_point LastSitEvent{};
        // Getting on and off (see SeatPhase). ClimbPending: they just boarded, so they climb on when first seated here
        // (not when seated again after a load).
        SeatPhase Phase{SeatPhase::Seated};
        bool ClimbPending{};
        bool TransitionAnimated{}; // the climb/dismount animation event was accepted
        NiPoint3 ClimbFrom{}; // where they stood when they started to climb on
        float ClimbFromHeading{};
        bool ClimbSat{}; // climbing: the riding pose started (after the step to the horse's side)
        bool ClimbAnimRefused{}; // climbing: the mount clip was refused, so they're lifted in the riding pose instead
        std::chrono::steady_clock::time_point ClimbAnimStart{};
        float ClimbStepLength{}; // climbing with the mount clip: how long the step to where it starts takes (s)
        bool ClimbSwitchSent{}; // the riding state was sent at the end of the mount clip; onto the seat next frame
        NiPoint3 SettleOffset{}; // just up from the mount clip: where its last pose had the pelvis, from the seat (horse's axes)
        std::chrono::steady_clock::time_point SettleStart{};
        float ClimbHipUp{}; // climbing: pelvis above the feet while standing, when the riding pose started
        std::chrono::steady_clock::time_point PhaseStart{};
        std::chrono::steady_clock::time_point LastTransitionLog{};
        PoseSample Pose{};
        // Per-frame trace (diagnostics, see TraceSeat).
        std::chrono::steady_clock::time_point TraceUntil{};
        std::chrono::steady_clock::time_point NextTraceWindow{};
        NiPoint3 TraceHorse{};
        float TraceHeading{};
        bool HasTrace{};
        bool TraceMoving{};
    };

    // A horse copy another player rides on this client: the locomotion events sent to its behavior graph.
    struct MountAnimation
    {
        bool Moving{};
        SteadyFlag Sprinting{};
        bool Seen{};
        bool PairEnded{};
        uint32_t EventsSent{};
        std::chrono::steady_clock::time_point SeenSince{};
        std::chrono::steady_clock::time_point LastStats{};
        PoseSample Pose{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotifyRide(const NotifyRide& acMessage) noexcept;

    void TryBoard(Actor* apMount) noexcept;
    void TryBoardNearby() noexcept;
    void SendLeave() noexcept;
    void UpdateSeats() noexcept;
    void WatchLocalSeat() noexcept;
    void PlaceOnHorse(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat) noexcept;
    void Sit(Actor* apPassenger, Seat& aSeat) noexcept;
    // Seated anew (after Sit, or once the climb reached the riding state): the pose watch and locomotion start over.
    static void ResetSeatedPose(Seat& aSeat) noexcept;
    void KeepPose(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat) noexcept;
    void LogSeatStats(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat) noexcept;
    void TraceSeat(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept;
    void AnimateRemoteMounts() noexcept;
    void HoldCollisions(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept;
    // Puts the passenger's actor there (far above for one frame after their body left collisions, see HoldCollisions).
    static void PlacePassenger(Actor* apPassenger, const NiPoint3& acFeet, Seat& aSeat) noexcept;
    static void ReleaseCollisions(Seat& aSeat) noexcept;
    void TakeOffHorse(uint32_t aPassengerId, Seat& aSeat) noexcept;
    void StartClimb(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept;
    bool StartLeave(uint32_t aPassengerId, Seat& aSeat) noexcept;
    // Climbing/Leaving: places the passenger between the ground beside the horse and the seat; returns false once done.
    bool UpdateTransition(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept;
    bool UpdateClimb(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept;
    // Climbing with the game's mount clip: a step beside the horse, the clip, then the riding state on the seat.
    bool UpdateMountClimb(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept;
    // Where the riding pose's root (its pelvis) goes on the horse.
    NiPoint3 RidingSeat(Actor* apMount, const Seat& acSeat) const noexcept;
    // Where the passenger's feet go when seated, and which way the actor faces (see PlaceOnHorse).
    NiPoint3 SeatFeet(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat, float& aHeading) noexcept;
    // Where they stand beside the horse (getting on starts there, getting off ends there).
    NiPoint3 GroundBeside(Actor* apMount, const Seat& acSeat) const noexcept;
    // The local player's seat, in any phase.
    const Seat* LocalSeat() const noexcept;

    // The horse a remote player is riding on this client, if it's within reach of the local player.
    Actor* RiddenHorseNearby() const noexcept;
    bool IsRiddenByRemotePlayer(Actor* apMount) const noexcept;
    Actor* ActorOf(uint32_t aPlayerId) const noexcept;
    Actor* MountOf(uint32_t aServerId) const noexcept;
    uint32_t ServerIdOf(const Actor* apActor) const noexcept;
    String NameOf(uint32_t aPlayerId) const noexcept;

    World& m_world;
    TransportService& m_transport;

    TiltedPhoques::Map<uint32_t, Seat> m_seats; // passenger player id -> seat
    TiltedPhoques::Map<uint32_t, MountAnimation> m_mountAnimations; // horse copy form id -> its locomotion state
    bool m_activateWasDown{};
    bool m_controlsDisabled{};
    bool m_cameraWasFirstPerson{}; // the local passenger was in first person before getting on
    bool m_leaveSent{};
    std::chrono::steady_clock::time_point m_nextBoardAllowed{};
    std::chrono::steady_clock::time_point m_horseLostSince{};
    bool m_horseLost{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;
};
