/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the engine rules (each registers itself: KT1Register.h), their switches, configs, timers and the Lua namespace Spring.KT1.
// The only KT1 header stock files include. Each call below is one hook line in a stock file.

#ifndef KT1_REGISTRY_H
#define KT1_REGISTRY_H

#include <functional>
#include <memory>
#include <iosfwd>
#include <vector>

#include "Game/KT1/Data/Check.h"
#include "KT1Rule.h"
#include "Core/Registry/KeptEntry.h"
#include "Core/Registry/LuaLayers.h"
#include "Core/Registry/NameIndex.h"
#include "Core/SimHost/StartGate.h"
#include "Prof/KT1FrameCount.h" // KT1 hook: FrameCount (dev frame counters; stock files call KT1::FrameCount::*)

namespace KT1 {
	class Registry {
	public:
		static Registry& Get();

		// KT1 hook: Setup (CGame::Load, after the defs and the simulation are loaded, before LuaRules): switches and
		// configs, then every enabled synced rule's Start. Same moment on every machine, before any unit and any Allow call.
		static void Setup();
		// KT1 hook: registry (Game.cpp, before eventHandler.GameFrame): every enabled synced rule's frame, timed.
		static void GameFrame(int frame);
		// KT1 hook: registry (WorldDrawer, after the alpha particles above water): every enabled unsynced rule's draw, timed.
		static void DrawWorld(bool drawAboveWater);
		// KT1 hook: player message (CLuaHandle::HandleLuaMsg): the synced rules in their order until one has handled it
		static bool PlayerMessage(const std::string& msg, int player);
		// KT1 hook: registry (LuaSyncedRead::PushEntries): Spring.KT1 = { Rules, IsActive, <Name> = {...} }.
		static void PushLua(lua_State* L);

		// KT1 hook: registry (CGame::CGame): the sim host is reset and every rule destroyed; the next Get() makes fresh
		// rules, and the next game reads its own switches and configs.
		static void Reset();
		// KT1 hook: load guard (CGame::Load, before the saved game is read): throws content_error naming every running
		// synced rule that holds state the save does not have (Core/Registry/Persist.h, LUA-FREE H06 part 1)
		static void CheckLoad();
		// KT1 hook: save state (CCregLoadSaveHandler::SaveGame, after the engine's state): the KT1S block, one chunk per
		// running synced rule that declares Persist::Saved (Core/Registry/SaveChunks.h)
		static void SaveState(std::ostream& out);
		// each chunk SaveState would write now, by name: the save-hash log (System/Sync/SysHash.h) compares them one by one
		static void ForEachChunk(const std::function<void(const std::string& name, const std::string& bytes)>& fn);
		// KT1 hook: load state (CCregLoadSaveHandler::LoadGame, at its end): reads the block and each rule's chunk; throws
		// content_error for a missing or foreign block, a missing chunk, another version or a chunk read short
		static void LoadState(std::istream& in);

		Rule* Find(const char* name) const;         // by name, case-insensitive; nullptr when there is none
		// as Find, for a caller that asks per unit or per shot: `static constinit Registry::Kept rule{NAME};`, then rule.Get()
		class Kept {
		public:
			constexpr explicit Kept(const char* name): entry(name) {}
			Rule* Get() const { return entry.Get(build, [](const char* name) { return Registry::Get().Find(name); }); }
		private:
			Core::Registry::KeptEntry<Rule> entry;
		};
		// the named rule is on in the game being set up; asked before its rules are (the loading screen)
		static bool Runs(const char* name);
		// Run-time switch for an unsynced (draw-side) rule only, for the in-run draw A/B (F07 capture): a rule the game
		// switched on or to check may be turned off and on again; a synced rule, or one the game switched off, is refused.
		bool SetEnabled(const char* name, bool on);
		const std::vector<std::unique_ptr<Rule>>& All() const { return rules; }
		// LUA-FREE H07: every enabled synced rule's Lua-layer passes, in the gadget handler's order (id: the rule's index)
		const Core::Registry::LayerPasses& Passes() const { return layerPasses; }

	private:
		void EnsureInit();     // switches and configs, once a game is set up
		// once: every enabled synced rule's Start (Setup; a step only when Setup never ran); true when this call did it
		bool StartSynced();
		void StartUnsynced();  // once: every enabled unsynced rule's Start, at the first sim step or drawn frame

		std::vector<std::unique_ptr<Rule>> rules;
		Core::Registry::NameIndex<Rule> byName;   // the rules by Key(), for Find
		bool built = false, inited = false;
		static inline uint32_t build = 0, builds = 0;   // the build of `rules` now whole (0: none), for Kept; how many there were
		Core::SimHost::StartGate starts;
		Data::Source configSource = Data::Source::Default;   // mod option kt1_jsonconfig
		Core::Registry::LayerPasses layerPasses;
		void ListPasses();   // once, at the end of EnsureInit
	};
}

#endif
