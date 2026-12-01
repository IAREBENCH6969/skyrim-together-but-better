#pragma once

// Sharing vampirism and lycanthropy between players. A player asks another player who is a vampire, a Vampire Lord
// or a werewolf for their bite or their blood; that player has to accept, then the asking player's own client gives
// them the curse. Regular vampires and Vampire Lords are kept apart: a vampire's bite passes on Sanguinare Vampiris,
// a Vampire Lord's bite passes on the Vampire Lord power.

// What a player is, as their own client sees it.
enum class Bloodline : uint8_t
{
    None,
    Vampire,     // a regular vampire (vampire race), without the Vampire Lord power
    VampireLord, // a vampire with the Dawnguard Vampire Lord power (or in Vampire Lord form)
    Werewolf,    // has Beast Form (or is transformed)
    Count
};

// What the asking player wants from the other one.
enum class BloodGift : uint8_t
{
    VampireBite,     // from a vampire or a Vampire Lord: Sanguinare Vampiris, turns them after three days
    VampireLordBite, // from a Vampire Lord only: the Vampire Lord power (a non-vampire is infected first)
    WerewolfBlood,   // from a werewolf only: Beast Form
    Count
};

// The form the giver is in when they give the gift: picks the animation everyone plays. Sent by the giver, as other
// clients' copies of them may not have caught up with a transformation yet.
enum class BloodForm : uint8_t
{
    Mortal,
    VampireLord, // transformed into a Vampire Lord
    Werewolf,    // transformed into a werewolf
    Count
};

enum class BloodlineAction : uint8_t
{
    Report,  // State is the sender's bloodline (sent when it changes, and now and then)
    Ask,     // ask PlayerId for Gift
    Accept,  // give Gift to PlayerId, who asked for it; Form is the sender's form
    Decline, // turn PlayerId down (Reason says why)
    Cancel   // withdraw the sender's own request
};

enum class BloodlineEvent : uint8_t
{
    State,   // PlayerId's bloodline is State
    Asked,   // PlayerId asks you for Gift
    Granted, // PlayerId accepted: you receive Gift
    Closed,  // the request between you and PlayerId ended, see Reason
    Feed     // PlayerId, in Form, gave Gift to TargetId: play the bite or blood animation on both of them
};

enum class BloodlineCloseReason : uint8_t
{
    Completed,   // to the giver: the gift was given
    Declined,
    Cancelled,
    Expired,
    Disconnected,
    NotEligible, // one of you can't give or receive this (already turned, wrong bloodline, vampire asking a werewolf...)
    TooFar,      // the giver wasn't next to you
    Count
};

// Whether a player with this bloodline can give the gift.
constexpr bool CanGiveBloodGift(Bloodline aGiver, BloodGift aGift) noexcept
{
    switch (aGift)
    {
    case BloodGift::VampireBite: return aGiver == Bloodline::Vampire || aGiver == Bloodline::VampireLord;
    case BloodGift::VampireLordBite: return aGiver == Bloodline::VampireLord;
    case BloodGift::WerewolfBlood: return aGiver == Bloodline::Werewolf;
    default: return false;
    }
}

// Whether a player with this bloodline can receive the gift. Werewolves can't catch Sanguinare Vampiris and the two
// curses don't mix, so each one needs a player who has neither (except a vampire getting a Vampire Lord's bite).
constexpr bool CanReceiveBloodGift(Bloodline aReceiver, BloodGift aGift) noexcept
{
    switch (aGift)
    {
    case BloodGift::VampireBite: return aReceiver == Bloodline::None;
    case BloodGift::VampireLordBite: return aReceiver == Bloodline::None || aReceiver == Bloodline::Vampire;
    case BloodGift::WerewolfBlood: return aReceiver == Bloodline::None;
    default: return false;
    }
}
