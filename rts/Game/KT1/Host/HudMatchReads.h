/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: match facts the native HUD panels show (LUA-FREE U02, U06, U08), with the Spring call-outs' own disclosure.

#ifndef KT1_HOST_HUD_MATCH_READS_H
#define KT1_HOST_HUD_MATCH_READS_H

#include "HudKit.h"

namespace KT1 {

struct HudArmy {
	int team = 0, leader = -1, allyTeam = 0;
	bool ai = false, dead = false, gaia = false;
	bool mutual = false;             // allied with my team both ways
	std::string name, side;          // the AI's, else the leader's name, else "Army <n>"
	unsigned rgb[3] = {0, 0, 0};
};
struct HudPlayer {
	int id = 0, team = 0;
	std::string name;
	bool active = false, spectator = false;
	bool missing = false;            // the match has not started and this player is not in it yet
	float ping = 0.0f;               // seconds; missing: since when it has not connected, 0 while it loads
	float load = 0.0f;    // its share of frame time spent simulating, 0..1
};

namespace HudMatch {
	std::vector<HudArmy> Armies();                  // Spring.GetTeamList order, the gaia army included (marked)
	std::optional<HudArmy> Army(int team);
	std::vector<HudPlayer> Players();               // Spring.GetPlayerList order
	std::optional<HudPlayer> Player(int id);
	bool HostSilent(int seconds);                   // nothing has come from the host for longer than this; never on the host itself
	int MyTeam();                // the army in view
	int OwnTeam();               // the army I play, also while an ally's is in view: the sender of my messages
	int OwnAllyTeam();
	bool MayFocus(int team);     // my view may turn to this army: my own or an ally's I command
	bool Focus(int team);
	int MyAllyTeam();
	int MyPlayer();
	bool Spectating();
	bool Watches();              // an observer from the start (or a replay's viewer): no army here was ever mine
	bool Plays(int player);          // chat and allied pings: a player, or a defeated one whose human ally still plays
	bool FullView();
	bool Replay();
	std::string LocalSave();
	std::string LocalReplay();   // the recording this machine opened, empty for a remote viewer
	bool Cheating();
	bool Paused();
	bool ReplayPaused();         // a local replay's pause as asked for here: Paused() stays false in a replay
	float WantedSpeed();
	float ActualSpeed();
	int Frame();                                    // Spring.GetGameFrame
	float FramesPerSecond();                        // Game.gameSpeed
	float Seconds();                                // Spring.GetGameSeconds
	bool Allied(int a, int b);
	std::string MapName();
	std::string SetupText();  // the start script of the running match; a loaded game's is the one its save holds
	bool ReplayLost();        // this match is recorded, and the recording is certain not to reach the disk
	std::string DemoName();   // this match's recording, without folders; empty when none is made
	HudKit::Value GameParam(const char* key);       // Spring.GetGameRulesParam
	HudKit::Value TeamParam(lua_State* L, int team, const std::string& key);
	float Float(const HudKit::Value& value, float def);
	bool IsOne(const HudKit::Value& value);         // == 1
	std::string String(const HudKit::Value& value);
	std::string ModOption(const std::string& key);
	std::vector<std::pair<std::string, std::string>> ModOptions();
	struct Stored { float current = 0, capacity = 0; };
	std::optional<Stored> Resources(lua_State* L, int team, bool metal);   // nothing: withheld
	std::vector<int> Selection();                   // Spring.GetSelectedUnits
	void ClearSelection();                          // Spring.SelectUnitArray({})
	struct UnitFacts {
		bool valid = false;
		float x = 0, y = 0, z = 0;
		float health = 0, maxHealth = 0, build = 0;
	};
	UnitFacts Unit(lua_State* L, int id);           // an allied unit's place and health
	struct DefFacts { bool valid = false, commandUnit = false, fixed = false, presentation = false; std::string title; };
	DefFacts Def(int id);                           // fixed: immobile, a building or without speed
	std::string Config(const char* key);            // Spring.GetConfigString(key, "")
	void SetConfig(const char* key, const std::string& value);
	struct Camera { std::string name; std::map<std::string, float> state; };
	Camera CameraState();                           // Spring.GetCameraState without its mode number
}

} // namespace KT1

#endif
