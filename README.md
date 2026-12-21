# Skyrim Together But Better

An unofficial add-on for [Skyrim Together Reborn](https://github.com/tiltedphoques/TiltedEvolution) (TiltedEvolution)
with extra co-op features. All credit for Skyrim Together goes to the Tilted Phoques team; this repository only adds
the changes below on top of their `dev` branch, under the same GPL-3.0 license.

**Latest: [v1.4.6](https://github.com/IAREBENCH6969/skyrim-together-but-better/releases/tag/v1.4.6-addon)**, a small add-on that
installs beside the official Skyrim Together Reborn files and replaces none of them.

## Features

- **Emote wheel** *(new in v1.4.6)*: hold **G** for a wheel of 94 of the game's own idle animations in 8 pages
  (greetings, gestures, emotions, music and dance, sitting and resting, faith, chores, soldier). Let go of G over one,
  or tap G and click one, to play it; every other player sees it. Poses such as sitting, lying down or playing the
  lute last until you walk or jump, or pick Stop in the middle of the wheel, and players who join later see them too.
- **RaceMenu characters are shared** *(v1.4.4)*: other players see your RaceMenu look (extra face sliders,
  sculpting, overlays/tattoos, body morphs, bone scales). Needs [RaceMenu](https://www.nexusmods.com/skyrimspecialedition/mods/19080)
  on each player's game (works with RaceMenu 0.5.0.0 for 1.7.104); players without it just see the vanilla look.
- **Hearthfire house sync** *(v1.4)*: the Lakeview Manor, Windstad Manor or Heljarchen Hall you build shows up
  in the other players' games, and they can walk in and look around. Only the owner can use the building tools on
  their plot. When a player leaves the session, their own game's plots go back exactly as they were.
- **SkyBuild sync** *(v1.3.1)*: with [SkyBuild](https://www.nexusmods.com/skyrimspecialedition/mods/196275)
  installed, every player sees the houses others build (placing, moving and removing pieces) and the terrain they
  sculpt. The server keeps the shared builds, so players who join later or after a restart see them too. Needs the
  co-op `SkyBuild.dll` from the release zip; its source change is in `Tools/skybuild-coop`.
- **Group fast travel** *(v1.3)*: when a party member fast travels from the map, the rest of the party is asked
  "*Name* fast traveled to *place*. Join them?" Answer with **Join** / **Decline** in the F2 overlay, or press **Y** / **N**
  in game. Joining takes you to their side. It's refused in combat or on a horse, and the offer lapses after a minute.
- **Ride a horse together** *(v1.2, smoother in v1.4.3)*: one player rides and steers, a second player presses **E**
  next to that horse to climb on behind them, and **E** again to get off. Every player sees both riders on the horse.
  If both press **E** on a free horse at the same moment, the first one the server hears drives and the other sits
  behind.
- **Share vampirism and lycanthropy** *(v1.1)*: in the F2 player list, ask a vampire, Vampire Lord or werewolf player for
  their bite or blood. They must accept, and both of you see the game's own paired animations (Serana's bite, Harkon's
  bite in Lord form, the Companions' blood ritual).
- **Trading**: trade items and gold with another player from the F2 player list; both players must accept.
- **Revive**: at 0 health you go down for 30 seconds with a countdown; a teammate presses E to revive you with one of
  their healing potions, and everyone sees you get back up.
- **Shared map markers**: everyone sees each other's custom map marker, in that player's colour.
- **Players on the map and compass**: other players show as coloured arrows on the world map and dots on the compass,
  one colour per player slot.
- **Crafted potions and poisons sync** between players, including poisons applied to weapons.
- **Steam join**: friends join the host's session from the Steam friends list, no port forwarding needed.
- **Party re-invite fix**: a player can be invited again after missing or declining an invite.

Every player and the server host need the add-on. Add-on players can't join normal Skyrim Together servers, and normal
players can't join add-on servers.

## Requirements

- **Skyrim Special Edition or Anniversary Edition on Steam, game version 1.7.104.**
- **[SKSE64](https://skse.silverlock.org/)** for that game version.
- **[Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)** by meh321: the newest
  "All in one" file that includes `versionlib-1-7-104-0.bin`.
- **[Skyrim Together Reborn](https://www.nexusmods.com/skyrimspecialedition/mods/69993)** 1.8.1 or newer, installed and
  working.
- Optional: **[SkyBuild](https://www.nexusmods.com/skyrimspecialedition/mods/196275)** 0.0.3b for shared building, with
  the co-op `SkyBuild.dll` from the release zip in place of its own.
- Optional: **[RaceMenu](https://www.nexusmods.com/skyrimspecialedition/mods/19080)** 0.5.0.0 (for 1.7.104) to share
  RaceMenu looks.

## Download and install

Download `SkyrimTogetherButBetter-v1.4.6-addon.zip` from the
[Releases](https://github.com/IAREBENCH6969/skyrim-together-but-better/releases) page. Full steps for Mod Organizer 2,
Vortex and manual installs are in the README inside the zip. In short:

1. Install Skyrim Together Reborn the normal way and check it starts.
2. Install the add-on. In MO2, install the zip as its own mod and tick it, next to the ticked Skyrim Together Reborn
   mod; nothing is copied or merged, the add-on uses the official files where they are. With Vortex or by hand, its
   files go into the same `SkyrimTogetherReborn` folder. Nothing official is overwritten; the add-on's files have
   their own names: `SkyrimTogetherButBetter.exe`, `EarlyLoadButBetter.dll`, `TPProcessButBetter.exe`,
   `SkyrimTogetherButBetterServer.exe`, `STServerButBetter.dll` and the `UIButBetter` folder.
3. Start the game with **SkyrimTogetherButBetter.exe**, and host with **SkyrimTogetherButBetterServer.exe**.
   The official `SkyrimTogether.exe` still starts plain Skyrim Together.

## Changelog

- **v1.4.6** (add-on): emote wheel.
  - Hold **G** to open a wheel of 94 vanilla idle animations in 8 pages; let go over one (or tap G and click) to play
    it. Every player sees your emote, and a player who joins later sees a pose you are holding.
  - Poses (sitting, lying down, leaning, playing an instrument...) end when you walk or jump, or with Stop in the
    middle of the wheel. Picking a new emote while one is playing switches to it.
  - G is not bound in the base game; if another mod uses G, both will react to it.
  - The server only accepts the exact same build, so every player and the host need v1.4.6.
- **v1.4.5** (add-on): TPProcessButBetter helper processes now close themselves when the game exits or is killed.
  - Before, killing or crashing `SkyrimTogetherButBetter.exe` could leave its `TPProcessButBetter.exe` processes
    running in the background.
  - The server only accepts the exact same build, so every player and the host need v1.4.5.
- **v1.4.4** (add-on): RaceMenu characters are shared.
  - Other players see your RaceMenu look: extra face sliders, sculpting, overlays/tattoos, body morphs and bone
    scales. Needs RaceMenu on each player's game (works with RaceMenu 0.5.0.0 for 1.7.104); players without it just
    see the vanilla look.
  - Works with RaceMenu builds made with CommonLibSSE NG (fixes a crash when a look was shared on connect).
  - The server only accepts the exact same build, so every player and the host need v1.4.4.
- **v1.4.3** (add-on): smoother horse sharing.
  - When both players get on the same free horse at the same moment, the server decides: the first one it hears
    drives, and the other is seated behind them on every player's screen. Before, both could end up driving.
  - On the passenger's screen, the driver now stays steady in the saddle: about half the wobble at a gallop.
  - The passenger's riding animation follows the horse: walking, galloping and stopping start in the same frame as
    the horse's. Before, a gallop could start or stop up to 4 seconds late, and on their own screen the passenger
    sometimes sat in a still pose that didn't move with the horse at all.
  - The server only accepts the exact same build, so every player and the host need v1.4.3.
- **v1.4.2** (add-on): nothing is copied any more. Installed as its own Mod Organizer 2 mod, v1.4.1 copied the
  browser files (`libcef.dll` and friends) from Skyrim Together Reborn into its own folder on the first start; v1.4.2
  uses them where they are, and still needs Skyrim Together Reborn installed (it says so if it isn't). No gameplay
  changes, but the server only accepts the exact same build, so every player and the host need v1.4.2.
- **v1.4.1** (add-on): installed as its own Mod Organizer 2 mod, v1.4 did nothing when started, because
  `libcef.dll` and `EarlyLoad.dll` weren't next to it. The add-on now has its own `EarlyLoadButBetter.dll`, loads
  `libcef.dll` late, and on the first start copies the browser files from the user's Skyrim Together Reborn install
  (or explains what's missing).
- **v1.4** (add-on): Hearthfire house sync. Each player's built Hearthfire house shows up in the other players' games
  (enter through the door, see the rooms and furniture the owner built). Other players can't use the owner's
  workbenches, and the house quests are no longer shared through quest sync. A guest's plots are put back when they
  disconnect, and the server remembers houses in `hearthfire_houses.bin`. Also includes the v1.3.1 SkyBuild sync.
- **v1.3.1** (add-on): SkyBuild sync. Houses players build and terrain they sculpt with SkyBuild show up for every
  player and are kept by the server for players who join later. Ships a co-op build of SkyBuild 0.0.3b's
  `SkyBuild.dll`, which also fixes SkyBuild failing to load next to Skyrim Together ("failed to create trampoline").
- **v1.3** (add-on): group fast travel. Party members are offered to join a player who fast traveled from the map
  (overlay Join / Decline, or Y / N in game); joining puts you beside them. The offer waits until the traveler has
  arrived, so you never land at the spot they left. Refused in combat or on a horse.
- **v1.2.2** (add-on): the add-on installs beside the official files instead of over them, with its own file names
  (see above). Tested in game with two players.
- **v1.2.1** (add-on): first add-on package for the official Skyrim Together Reborn 1.8.1+. It overwrote official files;
  replaced by v1.2.2.
- **v1.2**: ride one horse together. Also fixed other players' horses getting stuck in the mount animation and a rider
  flying up while getting on.
- **v1.1**: share vampirism and lycanthropy (vampire's bite, Vampire Lord's bite, werewolf's blood) with the game's own
  paired animations; race changes now show up for other players right away. Address Library bundled in the full package.
- **v1.0**: first release, a full portable Mod Organizer 2 package: trading, revive, shared map markers, players on the
  map and compass, crafted potion and poison sync, Steam join, party re-invite fix.

Releases up to v1.2 were full packages that replaced Skyrim Together; they are still on the
[Releases](https://github.com/IAREBENCH6969/skyrim-together-but-better/releases) page.
`Tools/portable-mo2` has the scripts for the portable Mod Organizer 2 package.

---
# Skyrim Together
#### codename "TiltedEvolution"
[![GitHub release](https://img.shields.io/github/v/release/tiltedphoques/TiltedEvolution?color=23314E)](https://github.com/tiltedphoques/TiltedEvolution/releases)
[![Nexus Mods](https://img.shields.io/badge/Nexus%20Mods-download-FB923C?logo=nexusmods&logoColor=white)](https://www.nexusmods.com/skyrimspecialedition/mods/69993)
[![Language](https://img.shields.io/github/languages/top/tiltedphoques/TiltedEvolution?logo=cplusplus&color=F34B7D&logoColor=white)](https://github.com/tiltedphoques/TiltedEvolution)
[![Build status](https://github.com/tiltedphoques/TiltedEvolution/actions/workflows/windows.yml/badge.svg)](https://github.com/tiltedphoques/TiltedEvolution/actions/workflows/windows.yml)
[![Build linux](https://github.com/tiltedphoques/TiltedEvolution/actions/workflows/linux.yml/badge.svg)](https://github.com/tiltedphoques/TiltedEvolution/actions/workflows/linux.yml)
[![Discord](https://img.shields.io/discord/247835175860305931.svg?label=&logo=discord&logoColor=ffffff&color=7389D8&labelColor=6A7EC2)](https://discord.gg/skyrimtogether)

<img src="https://avatars.githubusercontent.com/u/52131158?s=200&v=4" align="right"
     alt="Size Limit logo by Anton Lovchikov" width="110" height="100">

TiltedEvolution is a framework created to enable multiplayer in Bethesda games, currently supporting **Skyrim Special Edition**.

## Getting started
To play Skyrim Together, go to the [nexus page](https://www.nexusmods.com/skyrimspecialedition/mods/69993).

For general information, go to the [TiltedEvolution Wiki](https://wiki.tiltedphoques.com/tilted-online/).

Check out the [build guide](https://wiki.tiltedphoques.com/tilted-online/technical-documentation/build-guide) for setup and development info on the project. When writing code, check the CODE_GUIDELINES.md and make sure to run clang-format!

## Reporting bugs
If you would like to report a bug please report them in the "Issues" tab on this page. Detailed and reproducible bug reports are of great importance for the development of the project.

## Contributing
Have some experience in C++, and want to help advance the project faster? Contribute!
- Check the issues, it's a good place to start when you don't know what to do.
- Fork the repository and create pull requests to this repository.
- Create pull requests to the "dev" branch, not to master.
- Try to keep your code clean, following the code guidelines.

## Main project source tree

* [**client/**](./Code/client): Skyrim SE client: engine hooks, reverse-engineered game types and the sync logic.
* [**immersive_launcher/**](./Code/immersive_launcher): `SkyrimTogether.exe`, which starts the game with the client loaded.
* [**immersive_elf/**](./Code/immersive_elf): `EarlyLoad.dll` helper DLL for the launcher. Detects if Mod Organizer 2 was injected first.
* [**tp_process/**](./Code/tp_process): Worker for the CEF (Chromium Embedded Framework) overlay.
* [**skyrim_ui/**](./Code/skyrim_ui): In-game UI, written in Angular/TypeScript.
* [**server/**](./Code/server): Game server (`STServer.dll`).
* [**server_runner/**](./Code/server_runner): Dedicated server executable that hosts the server DLL.
* [**encoding/**](./Code/encoding): Network message and struct definitions shared by the client and server.
* [**common/**](./Code/common), [**base/**](./Code/base): Shared utilities.
* [**components/**](./Code/components): Shared modules (console/settings, ESP loader, resources, ImGui).
* [**tests/**](./Code/tests): Unit tests.
* [**GameFiles/**](./GameFiles): Plugins, scripts and assets shipped with the mod.
* [**Libraries/**](./Libraries): Networking, hooking, reverse-engineering and UI libraries (git submodules).
* [**Tools/**](./Tools): Reverse-engineering and address scripts.

## License
[![GNU GPLv3 Image](https://www.gnu.org/graphics/gplv3-127x51.png)](http://www.gnu.org/licenses/gpl-3.0.en.html)

TiltedEvolution is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
