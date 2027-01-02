/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the rows of the Options screen (code/LuaUI/frontend/screens/options.lua): the video rows of the engine's
// settings, and the rows Lua hands over (the HUD's and the sound's options).

#ifndef KT1_UI_FRONT_OPTION_ROWS_H
#define KT1_UI_FRONT_OPTION_ROWS_H

#include "FrontHost.h"

namespace KT1::Front {

struct OptionRow {
	std::string id, tab, label, head;                 // head: a heading above the row
	std::vector<Value> values;
	Value def;
	std::function<std::string(const Value&)> show;    // none: on/off, or the value's text
	std::function<Value()> get;
	std::function<void(const Value&)> set;
	bool restart = false, display = false;            // restart: takes effect at the next start
	std::string key;                                  // an effect switch's setting
	std::string Text(const Value& v) const;
};

// the display rows' changes are one plan: "" or 0 stays as it is
struct DisplayChange {
	std::string mode, size;                           // "Windowed", "1280x720"
	int monitor = 0;
	int refresh = -1;                               // -1: unchanged, 0: auto, >0: Hz
};
void ChangeDisplay(Host& host, const DisplayChange& change);

// what an option does, in a sentence or two (game/strings, "options.info.<id>"); empty: none written
std::string OptionInfo(const std::string& id);
std::string InfoMark();                           // the circle with an i before an option's name
std::vector<OptionRow> VideoRows(Host& host);
void OutsideRows(Host& host, const char* list, std::vector<OptionRow>& rows);   // "hud", "sound"
// the rows' values a preset sets, by row id
std::vector<std::pair<std::string, Value>> PresetRows(const std::string& preset);
// the rows a choice sets besides its own; they must follow it, or their old values are written over it
std::vector<std::pair<std::string, Value>> FollowingRows(const std::string& id, const Value& value);

} // namespace KT1::Front

#endif
