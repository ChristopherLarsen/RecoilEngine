/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end, inside a match (code/LuaUI/frontend/widgets/fe_ingame.lua; UI-SPEC SCR-11, SCR-14, SCR-17): the game menu,
// the match info, the pages over the match and the end of the game.

#ifndef KT1_UI_FRONT_GAME_MENU_H
#define KT1_UI_FRONT_GAME_MENU_H

#include "GameFiles.h"
#include "GameCheats.h"
#include "ScreenStats.h"

namespace KT1::Front {

class GameMenu {
public:
	explicit GameMenu(Host& h);
	void Update(float dt);
	bool Key(int key, bool shift);      // false: nothing is open, the key is not the front end's
	void Open(int recallVote);          // recallVote: my team's, 1 while it runs
	void Go(const std::string& name);
	void ChatCommand(const std::string& command, const std::string& slot);
	void Back();
	void OutsideRead();                 // the option rows are there
	void Over(const std::vector<int>& winners, int playedSide, bool dead);
	bool InfoOpen() const { return infoOpen; }
	void ToggleInfo();                  // the match info by its key
	void Out();                         // my army is defeated and the match goes on
	bool CanSave() const;
	bool CanLoad() const;
	bool Page() const { return !page.empty(); }
	const std::string& PageName() const { return page; }
	bool Ended() const { return ended; }
	Screen* Find(const std::string& name);

	GameFiles files;
	std::function<void(bool)> full;     // a page covers the match: the HUD goes and comes back

private:
	CheatPicks cheats;
	struct Item { const char* key; Fn fn; bool primary = false, disabled = false; const char* action = nullptr; };   // action: its key is shown
	void AddMatch(std::vector<Item>& items, bool replay, bool several, int recallVote);
	void AddLeave(std::vector<Item>& items, bool replay, bool several);
	void ShowPage(const std::string& name);
	void AskFirst(const char* title, const char* text, const char* yes, bool plain, const Fn& go);
	void EndGame(bool replay);
	void Results(bool final = false);
	void Leave();                       // to the main menu, or to the desktop when there is no menu
	void Rematch();
	void ReturnToMenu();
	void Info();
	void Banner();
	bool CanMenu() const { return !host.Folder().empty() && !host.data.Catalog().maps.empty(); }
	void Quit() { host.Quit(); }

	Host& host;
	std::unique_ptr<Screen> options;
	std::unique_ptr<Stats> stats;
	Pane banner;
	std::string page;                   // the page that is up, empty: none
	bool menuReturn = false;            // it was opened from the menu: Back reopens it
	bool wantOptions = false;
	bool infoOpen = false;
	bool ended = false;
	bool finalResults = false;          // the score screen is the match's last page: leaving it leaves the match
	std::string outcome = "unknown";
	std::vector<int> winners;
};

} // namespace KT1::Front

#endif
