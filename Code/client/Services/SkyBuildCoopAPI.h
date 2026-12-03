#pragma once
// SkyBuild co-op bridge: a small C interface that lets a multiplayer mod share
// what players build and sculpt. SkyBuild itself never talks to the network.
//
// Usage from another DLL:
//   auto get = reinterpret_cast<SkyBuildCoop_GetAPI_t>(
//       GetProcAddress(GetModuleHandleW(L"SkyBuild.dll"), "SkyBuildCoop_GetAPI"));
//   const SkyBuildCoopAPI* api = get ? get(SKYBUILD_COOP_API_VERSION) : nullptr;
//
// Every function must be called on the game's main thread.
#include <cstdint>

#define SKYBUILD_COOP_API_VERSION 1u

extern "C" {

// A shared object or building. group names the shared world (the multiplayer
// server); id is unique inside it. {0, 0} means "not shared".
struct SkyBuildCoopTag {
  std::uint64_t group;
  std::uint64_t id;
};

struct SkyBuildCoopObject {
  SkyBuildCoopTag tag;
  SkyBuildCoopTag building;
  std::uint32_t baseForm;  // the placed base object
  std::uint32_t cellForm;  // the cell it stands in
  std::uint32_t worldForm; // its worldspace, 0 in interiors
  std::uint32_t refForm;   // local reference; ignored by ApplyObject
  float position[3];
  float rotation[3];
  float scale;
  float buildingOrigin[3];
  float buildingYaw;
  std::int32_t grid[3];
  std::uint8_t sideY;
  std::uint8_t reserved[3];
  std::uint8_t packId[16];
  std::uint8_t itemId[16];
};

enum SkyBuildCoopEventType : std::uint32_t {
  // A shared object was placed, moved or rebuilt. object is filled.
  kSkyBuildCoopObjectChanged = 1,
  // A shared object was removed. object.tag is filled.
  kSkyBuildCoopObjectRemoved = 2,
  // Terrain in cellForm was sculpted, undone or redone. Read it with
  // GetTerrainCell.
  kSkyBuildCoopTerrainChanged = 3,
  // Terrain in cellForm was restored to the original landscape.
  kSkyBuildCoopTerrainRestored = 4,
};

struct SkyBuildCoopEvent {
  std::uint32_t type;
  std::uint32_t cellForm;
  SkyBuildCoopObject object;
};

struct SkyBuildCoopAPI {
  std::uint32_t version;
  // Starts (non-zero) or stops (0) sharing. While sharing, newly built objects
  // are tagged with this group and every change is reported by PollEvents.
  void (*SetGroup)(std::uint64_t group);
  // Takes up to max pending events. Terrain is reported once a stroke ends.
  std::uint32_t (*PollEvents)(SkyBuildCoopEvent *out, std::uint32_t max);
  // Creates or moves the object with this tag. Objects in cells that are not
  // loaded are kept and built when the cell loads.
  bool (*ApplyObject)(const SkyBuildCoopObject *object);
  // Removes the object with this tag, if this game has it.
  bool (*RemoveObject)(SkyBuildCoopTag tag);
  // Lists shared objects of a group. Returns the total count, which may be
  // more than max.
  std::uint32_t (*ListObjects)(std::uint64_t group, SkyBuildCoopObject *out,
                               std::uint32_t max);
  // Copies the edited terrain of a cell. Returns its full size (0 when the cell
  // is not edited); nothing is copied when cap is too small.
  std::uint32_t (*GetTerrainCell)(std::uint32_t cellForm, std::uint8_t *out,
                                  std::uint32_t cap);
  // Replaces a cell's terrain with data from GetTerrainCell. size 0 restores
  // the original landscape. Applied as soon as SkyBuild is idle.
  bool (*ApplyTerrainCell)(std::uint32_t cellForm, const std::uint8_t *data,
                           std::uint32_t size);
  // Lists cells with edited terrain. Returns the total count.
  std::uint32_t (*ListTerrainCells)(std::uint32_t *out, std::uint32_t max);
};

using SkyBuildCoop_GetAPI_t = const SkyBuildCoopAPI *(*)(std::uint32_t version);
}
