/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: a HUD panel with front-end screens in a document of its own (FrontMenu, FrontGame): the front end's part of
// the HUD profile, the asks that only Lua can run (LuaUI/frontend/lib/front_glue.lua) and the named access to a screen.

#ifndef KT1_UI_FRONT_PANEL_H
#define KT1_UI_FRONT_PANEL_H

#include "FrontHost.h"

#include "Game/KT1/Host/HudKit.h"

namespace KT1::Front {

// the HUD's parts that hiding the HUD leaves drawn (hudparts.lua)
inline constexpr const char* HUD_PARTS[] = {"lcol", "rcol", "chatfeed", "chatline", "minimap", "cmdblock", "selstrip", "clockbar", "alerts", "caption", "ucard", "bands", "offer",
	"paused", "gameover", "connection"};

class FrontPanel: public HudKit::Panel {
protected:
	explicit FrontPanel(const RuleInfo& info): Panel(info) {}
	bool Open(const char* file, const HostIds& ids);      // loads the document and makes the host
	void CloseDocument();                                 // the screens are gone with their panes first: see ClearPanes
	void ClearPanes();                                    // the document's listeners point into the screens
	Value ReadProfile() const;                            // only inside Update and Event
	void AskOutside() const;                              // front_glue.lua looks at it each step
	bool GivenOutside();                                  // reads the rows it left in the HUD's table; false: none yet
	int Access(Screen* screen);                           // (screen, access, arguments): pushes its results
	void Drain();                                         // runs what the screens asked
	virtual bool Own(const Front::Ask& ask) = 0;          // false: for Lua

	std::unique_ptr<Host> host;

private:
	void WriteProfile(const Value& key, const Value& value) const;
	Rml::ObserverPtr<Rml::Element> document;
};

} // namespace KT1::Front

#endif
