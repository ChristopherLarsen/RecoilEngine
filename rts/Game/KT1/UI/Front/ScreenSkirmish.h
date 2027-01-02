/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the skirmish setup (code/LuaUI/frontend/screens/skirmish.lua). The state and its changes are in
// ScreenSkirmish.cpp, the markup in SkirmishView.cpp.

#ifndef KT1_UI_FRONT_SCREEN_SKIRMISH_H
#define KT1_UI_FRONT_SCREEN_SKIRMISH_H

#include "FrontScreens.h"

#include <array>

namespace KT1::Front {

namespace Look {                          // DESIGN: the screen's sizes in dp (UI-STYLE-01)
	constexpr int SLOT_ROW = 44, SLOTS_FRAME = 96, PALETTE = 40, COLUMN = 916, SPACE = 14, TABS = 38, HELP = 62, FRAME = 28;
	constexpr int OCCUPANT = 160, FACTION = 140, TEAM = 104, LEVEL = 124;
	constexpr float TURN = 6.2831853f, QUARTER = 1.5707963f, WIDE = 0.38f, TALL = 0.34f;   // the schematic's ellipse
	constexpr float STARTING = 30.0f;      // KT1 lint: allow frame-literal seconds the toast stays
}

class Skirmish final: public Screen {
public:
	explicit Skirmish(Host& h);
	void Enter() override;
	void Update(float) override;
	bool Key(int key, bool shift) override;
	std::vector<Value> Call(const std::string& name, const std::vector<Value>& args) override;

private:
	using Row = Core::Front::OptionRow;

	// state (ScreenSkirmish.cpp)
	void Remember() { host.Remember("setup", setup.cfg.ToValue()); }
	void Changed() { Remember(), Render(); }
	const Core::Front::Map* MapInfo() const { return setup.MapInfo(); }
	std::vector<const Core::Front::Map*> Rows() const { return host.data.Catalog().Rows(filter); }
	void SelectMap(const std::string& name);
	void StepMap(int by);
	bool RandomMap();
	void Place(int position);
	void Watch();                        // to the watch-only seat, or from it to an open slot
	std::string Invalid() const;         // why the match cannot start; empty: it can
	void Start();
	void Set(const Value& cfg);
	void SetFilter(const std::string& key, const std::string& value);
	void LoadFilter();
	void OpenRestrictions();
	void PickRestriction(const std::string& preset, const std::string& kind);
	void ToggleRestriction(const std::string& id, const std::string& key, const std::string& word);   // 15-070: a named preset or a unit family

	// markup (SkirmishView.cpp)
	void Render();
	void RenderMaps();
	void BindHelp();
	void Hook(const std::string& row, const std::string& text);
	std::string Header() const;
	std::string MapColumn();
	std::string Chips(const std::string& key, const std::string& prefix, const std::vector<std::pair<std::string, std::string>>& values, const std::string& now);
	std::string MapRow(const Core::Front::Map& m, int number) const;
	std::string Preview();
	std::string Rings(const std::vector<std::array<float, 2>>& spots);
	std::string Info() const;
	std::string Armies();
	std::string SlotRow(int i);
	std::string SlotDrops(int i);
	std::string SlotColour(int i);
	std::string SlotName(int i);
	std::string SlotLevel(int i);
	std::string Seats();
	std::string Palette(int i);
	std::string Options(int height);
	std::string OptionRowMarkup(int number, const Row& o);
	std::string RestrictionControl(const std::string& id, const Value& v);
	std::string MapOptionRows();
	std::string Standing() const;        // the foot's line of a setup that can start
	std::string Footer(const std::string& why);
	std::string ChangedMark(bool changed) const;
	std::string ShownChoice(const Row& o, const Value& v) const;
	std::string RestrictionLabel(const std::string& preset) const;
	std::string RowText(const Row& o, const std::string& key) const { return o.literal ? key : T(key); }
	std::vector<std::array<float, 2>> Starts(bool& real) const;
	std::string ShortMap() const;

	Host& host;
	Theme th;
	Pane list;                           // the map list is its own pane, so typing in the search box keeps the focus
	Core::Front::Setup setup;
	Core::Front::MapFilter filter;
	std::map<std::string, Fn> hooks;
	std::string tab = "Game", message, help;
	int selected = 0;                    // the slot a click on a start marker assigns
	int palette = -1;                    // the slot whose palette is open
	bool made = false;
};

std::string Occupant(const std::string& id);
std::string SizeName(const std::string& id);

} // namespace KT1::Front

#endif
