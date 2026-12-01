#pragma once

/**
 * @brief A paired idle between two players (a vampire's feed, the werewolf blood ritual), played by every client on
 * its own copies of the two.
 *
 * Remote copies are normally driven only by what their owner streams: their actions, movement and actor process are
 * held back. While a paired idle runs, the game has to drive both actors itself, so these checks let it through.
 */
namespace PairedAnimation
{
void Start(uint32_t aFirstFormId, uint32_t aSecondFormId, std::chrono::milliseconds aDuration) noexcept;
// Whether the actor is in a paired idle started on this client.
bool IsPlaying(uint32_t aFormId) noexcept;
} // namespace PairedAnimation
