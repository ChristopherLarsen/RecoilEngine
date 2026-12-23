/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// RR-1: the only keys the engine binds by itself (CKeyBindings::LoadDefaults), each with its reason. Every other key of a match
// comes from the game's action table (Keys.h). PARITY: lua/keymap/keymapper.lua:36-73 (the original loads only its own maps).
// Our map unbinds only the exact keys it owns, so an "Any+" line here stays live with every other modifier: add one only when
// that is wanted. No engine include.

#pragma once

#include <array>

namespace KT1::Core::HudActions {

struct StockKey { const char *key, *action, *why; };

inline constexpr std::array STOCK_KEYS{
	StockKey{"enter", "chat", "the engine's text line, where a match has no HUD; with a HUD the chat panel owns Enter"},
	StockKey{"pause", "pause", "where a match has no HUD; with a HUD the action pausegame owns it"},

	// the engine's text line; these act only while it is being written in (GameControllerTextInput)
	StockKey{"Any+enter", "edit_return", "text line: send"},
	StockKey{"Any+escape", "edit_escape", "text line: leave"},
	StockKey{"Any+tab", "edit_complete", "text line: complete a name"},
	StockKey{"Any+backspace", "edit_backspace", "text line: delete back"},
	StockKey{"Any+delete", "edit_delete", "text line: delete forward"},
	StockKey{"Any+home", "edit_home", "text line: to the start"},
	StockKey{"Alt+left", "edit_home", "text line: to the start"},
	StockKey{"Any+end", "edit_end", "text line: to the end"},
	StockKey{"Alt+right", "edit_end", "text line: to the end"},
	StockKey{"Ctrl+left", "edit_prev_word", "text line: a word back"},
	StockKey{"Ctrl+right", "edit_next_word", "text line: a word on"},
	StockKey{"Any+left", "edit_prev_char", "text line: a character back"},
	StockKey{"Any+right", "edit_next_char", "text line: a character on"},
	StockKey{"Any+up", "edit_prev_line", "text line: the line sent before"},
	StockKey{"Any+down", "edit_next_line", "text line: the line sent after"},
	StockKey{"Ctrl+v", "pastetext", "text line: paste"},

	// what our camera reads (KardashevCamera): held keys, so with any modifier
	StockKey{"Any+up", "moveforward", "camera: arrow pan"},
	StockKey{"Any+down", "moveback", "camera: arrow pan"},
	StockKey{"Any+right", "moveright", "camera: arrow pan"},
	StockKey{"Any+left", "moveleft", "camera: arrow pan"},
	StockKey{"Any+ctrl", "moveslow", "camera: the fast pan (ctrlFast)"},
	StockKey{"Any+shift", "movefast", "camera: the fast pan without ctrlFast"},
	StockKey{"Any+ctrl", "movetilt", "camera: the free camera's wheel tilt"},
	StockKey{"Any+alt", "moverotate", "camera: the free camera's turn"},
};

} // namespace KT1::Core::HudActions
