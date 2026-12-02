#pragma once

// Two players on one horse. The first player to get on a horse rides it as usual and steers it; a second player who
// presses Activate next to that horse climbs on behind them as a passenger. The passenger has no control: they sit
// behind the driver until they press Activate again, or the driver gets off.

// What a client asks the server for.
enum class RideAction : uint8_t
{
    Board, // sit behind the player riding MountId
    Leave, // get off the horse we sit on
    Count
};

// What the server tells clients.
enum class RideEvent : uint8_t
{
    Boarded, // PassengerId now sits behind DriverId on MountId
    Left,    // PassengerId got off MountId
    Refused, // sent to the asking player only: why they couldn't get on
    Count
};

// Why a player couldn't get on (Refused), or why they got off (Left).
enum class RideReason : uint8_t
{
    None,
    NotAMount,      // not a horse the server knows of
    NoDriver,       // nobody (no other player) is riding it
    SeatTaken,      // someone already sits behind the driver
    TooFar,         // the horse isn't near the asking player
    AlreadyRiding,  // the asking player already sits on a horse
    PlayerLeft,     // the driver or the passenger left the game
    MountGone,      // the horse left the world
    Count
};
