/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end, inside a match: saved games and recordings (code/LuaUI/frontend/widgets/fe_ingame.lua; UI-SPEC 9.4): the
// save, load and replay dialogs, the note beside a save, quick save and load.

#ifndef KT1_UI_FRONT_GAME_FILES_H
#define KT1_UI_FRONT_GAME_FILES_H

#include "FrontHost.h"

namespace KT1::Front {

class GameFiles {
public:
	explicit GameFiles(Host& h): host(h) {}
	void Update(float dt);
	void SaveDialog(Fn after);          // after: once the save is made; a cancelled save drops it
	void LoadDialog();
	void ReplayDialog();
	bool RestartReplay(int seconds, bool paused);   // seconds: fast-forward to them, below 0: from the start
	void Save(const std::string& name, Fn after = {});
	void Load(const std::string& file);

private:
	struct File { std::string path, name; };
	static std::vector<File> Saves();
	static bool Fits(const File& f);
	static bool WriteNote(const std::string& name);
	std::string List(const char* prefix, const char* none, void (GameFiles::*show)());
	void ShowLoad();
	void ShowReplays();
	void Picked(void (GameFiles::*run)(const File&));
	void AskLoad(const File& f);
	void AskDelete(const File& f);
	void Delete(const File& f);
	void Watch();
	void Say(const char* title, const std::string& text);

	Host& host;
	std::map<std::string, float> notes;  // the saves whose file is awaited: seconds left
	Fn chain;
	float chainLeft = 0.0f;
	std::vector<File> files;
	int sel = -1;
	std::string typed;
};

} // namespace KT1::Front

#endif
