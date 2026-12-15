/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: VersionGuard (version 1). Ends a game whose players run different engines, games or maps.
//
// Replaces:   the version guard of LuaRules/Gadgets/net_hash.lua (the hashes and dumps are the development gadget dev_net_hash.lua)
// Switch:     mod option kt1_versionguard (default on)
// Config:     none
// Timer:      KT1::VersionGuard
// Lua:        none
// Synced:     yes; saved (Persist::Saved)
//
// The engine only logs a warning when a client's game archive differs from the host's, and plays on. Every client sends the signature of
// its engine, game and map at step 2 as a message to the rules ("netver:<signature>"); the first to arrive is the reference, and the game
// ends for everyone at the first that differs from it.
//
// Differences from the Lua: the signature takes the archives' complete checksums (the engine made them while loading) in place of a
// fingerprint of the file list and the text files' sizes. A replay's viewer sends none.
// KT1 lint: allow direct-write the end of the game, as the gadget's GameOver

#include <string>

#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/GameVersion.h"
#include "Game/GlobalUnsynced.h"   // KT1 lint: allow sim-draw-include this client sends its own message; no synced state reads it
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/VersionGuard/VersionGuardState.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Lua/LuaHandle.h"
#include "Net/Protocol/NetProtocol.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/Log/ILog.h"
#include "System/Sync/SHA512.hpp"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace VG = Core::VersionGuard;
constexpr const char* NAME = "VersionGuard";
constexpr const char* PREFIX = "netver:";
constexpr size_t PREFIX_SIZE = 7;      // DESIGN: the length of PREFIX
constexpr int SEND_AT = 2;             // DESIGN (net_hash.lua): the step every client sends at

std::string Digest(const std::string& name) {
	sha512::hex_digest hex;
	sha512::dump_digest(archiveScanner->GetArchiveCompleteChecksumBytes(archiveScanner->ArchiveFromName(name)), hex);
	return std::string(hex.data());
}
std::string Signature() {
	return SpringVersion::GetSync() +   // the sync version, as the engine handshake (PreGame); GetFull adds build flags (headless, debug)
		 "|" + gameSetup->modName + "|" + gameSetup->mapName + "|game=" + Digest(gameSetup->modName) + "|map=" + Digest(gameSetup->mapName);
}

class VersionGuard : public Rule {
public:
	VersionGuard() : Rule({NAME, 1, true, "LuaRules/Gadgets/net_hash.lua (the version guard)", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override { CTimeProfiler::RegisterTimer("KT1::VersionGuard"); }
	uint32_t SaveVersion() const override { return VG::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		VG::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version != VG::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r);
		a(state);
		return a.Ok();
	}
	void GameFrame(int frame) override {
		if (frame != SEND_AT || gameSetup->hostDemo) return;
		const std::string text = PREFIX + Signature();   // this client's own: sent, never read by the step
		clientNet->Send(CBaseNetProtocol::Get().SendLuaMsg(gu->myPlayerNum, LUA_HANDLE_ORDER_RULES, 0, std::vector<uint8_t>(text.begin(), text.end())));
		LOG("[NETVER-SENT] ok=true %s", text.c_str() + PREFIX_SIZE);
	}
	bool PlayerMessage(const std::string& msg, int player) override {
		if (msg.compare(0, PREFIX_SIZE, PREFIX) != 0) return false;
		const std::string theirs = msg.substr(PREFIX_SIZE);
		const VG::Verdict v = state.Take(player, theirs);
		if (v == VG::Verdict::First) LOG("[NETVER] reference (player %d): %s", player, theirs.c_str());
		if (v != VG::Verdict::Differs) return true;
		const std::string name = playerHandler.IsValidPlayer(player) ? playerHandler.Player(player)->name : std::to_string(player);
		LOG("[NETMISMATCH] player %s runs a different game or engine version than player %d. Theirs: %s Other: %s. The game ends; install the same version and join again.",
			name.c_str(), state.player, theirs.c_str(), state.signature.c_str());
		game->GameEnd({});
		// PARITY: 01-056. GameEnd notifies the clients. Freeze the simulation as MatchEnd::Over does.
		MatchFreezeApi::Freeze();
		return true;
	}

private:
	VG::State state;
};

} // namespace

// ORDER: 110, reads nothing of the step
KT1_REGISTER_SYSTEM(VersionGuard, 110, VersionGuard)

} // namespace KT1
