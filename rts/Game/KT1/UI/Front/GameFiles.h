/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end, inside a match: saved games and recordings (code/LuaUI/frontend/widgets/fe_ingame.lua; UI-SPEC 9.4): the
// save, load and replay dialogs, the note beside a save, quick save and load.

#ifndef KT1_UI_FRONT_GAME_FILES_H
#define KT1_UI_FRONT_GAME_FILES_H

#include "FrontHost.h"
#include "Game/KT1/Core/Front/SaveRequest.h"

namespace KT1::Front {

std::vector<std::string> UserRecordings();

class GameFiles {
public:
	explicit GameFiles(Host& h): host(h) {}
	void Update(float dt);
	void SaveDialog(Fn after);          // after: once the save is made; a cancelled save drops it
	void LoadDialog();
	void ChatSlot(bool save, const std::string& slot);
	void ReplayDialog();
	void SaveReplayDialog();            // watching: a named copy; playing: a name for this match's recording
	bool RestartReplay(int seconds, bool paused);   // seconds: fast-forward to them, below 0: from the start
	void Save(const std::string& name, Fn after = {});
	void Load(const std::string& file);

private:
	struct File { std::string path, name; };
	struct Pending { float left = 0.0f; Core::Front::SaveRequest::Ptr request; };
	static std::vector<File> Saves();
	static unsigned Written(const std::string& file);
	static std::string Detail(const File& f);
	void ShowSave();
	bool CheckName();
	void NameDialog(Dialog d, const std::string& start);
	void KeepReplay(const std::string& name);
	static bool Fits(const File& f);
	std::string List(const char* prefix, const char* none, void (GameFiles::*show)());
	void ShowLoad();
	void ShowReplays();
	bool StartReplay(const std::string& path, int seconds, bool paused);
	void Picked(void (GameFiles::*run)(const File&));
	void AskLoad(const File& f);
	void AskDelete(const File& f);
	void Delete(const File& f);
	void Watch();
	void Say(const char* title, const std::string& text);

	Host& host;
	std::map<std::string, Pending> notes;  // the saves whose file is awaited
	Fn saveAfter;
	std::string saveName;
	bool saving = false;                 // the list on screen is the save dialog's
	Fn chain;
	float chainLeft = 0.0f;
	std::vector<File> files;
	int sel = -1;
	std::string typed;
};

} // namespace KT1::Front

#endif
