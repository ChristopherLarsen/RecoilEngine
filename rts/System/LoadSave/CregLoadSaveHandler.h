/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef CREG_LOAD_SAVE_HANDLER_H
#define CREG_LOAD_SAVE_HANDLER_H

#include <string>
#include <sstream>
#include "LoadSaveHandler.h"

class CCregLoadSaveHandler : public ILoadSaveHandler
{
public:
	CCregLoadSaveHandler();
	~CCregLoadSaveHandler();

	bool LoadGameStartInfo(const std::string& path, const CGameSetup* demoSetup) override;
	bool UsesFullState() const override { return fullState; }
	void LoadGame() override;
	void LoadAIData() override;
	void PostLoad() override;
	void SaveGame(const std::string& path) override;

protected:
	bool fullState = true;
	std::stringstream iss;
};

#endif // CREG_LOAD_SAVE_HANDLER_H
