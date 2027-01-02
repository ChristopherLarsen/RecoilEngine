/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U07: the build panel (code/LuaUI/Widgets/hud_build.lua). What stays in Lua parts comes by event: the templates, the
// upgrade table, a cell's icon markup.

#pragma once

#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudBuild/RepeatSelect.h"
#include "Game/KT1/Core/HudBuild/Types.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"

namespace KT1 {

class HudBuild final: public HudKit::Panel {
public:
	HudBuild();

protected:
	HudKit::Entry Doors() const override;
	void Attach() override;
	void Taken() override;
	void Update(float dt) override;
	int Event(const std::string& name) override;

private:
	using Def = HudUnits::Def;
	enum class Keys { Off, Types, Tiers, Items };
	struct Item {
		enum class Kind { Option, Template, TierUp, Arrow, Step, Upgrade } kind = Kind::Option;
		const Def* def = nullptr;
		bool builder = false;          // the card shows this builder's cost and time
		std::string label, why, name;  // name: an upgrade's
		int count = 0, index = 0;   // index: a template slot
	};
	using QueueCell = Core::HudBuild::QueueCell;
	using Run = Core::HudBuild::TaggedRun;
	struct Template { std::string label; int count = 0, icon = 0; };

	// selection and menu
	std::vector<int> Producers() const;
	std::vector<Run> Runs(int factory) const;
	static std::vector<Core::HudBuild::Run> Counts(const std::vector<Run>& runs);
	bool CommanderSelection(const std::vector<int>& sel) const;
	bool CanUpgrade(const std::vector<int>& sel) const;
	std::string Installed(int unit, const std::string& slot) const;
	std::string LockedWhy(const std::vector<int>& sel, const std::string& name) const;   // why no selected unit may order this upgrade yet
	float BuilderRate(int unit) const;
	const Core::HudBuild::Upgrades& SetOf(int unit) const;   // leaf 17-009: the command unit's, or a unit code's own (unit_upgrades)
	void NameUpgrades();
	void PortLeavesTest(float dt);   // test only: mod option kt1_portleavestest
	bool testDone = false;
	float testAge = 0.0f;
	void ShowUpgrade(const std::string& name, bool slotTab = false);   // UI-171: the hover card of a command-unit upgrade
	Core::HudBuild::UpgradeQueue Queued(int unit) const;
	using Model = std::array<std::array<std::vector<Item>, Core::HudBuild::TIERS>, Core::HudBuild::TYPES>;
	Model MenuModel(const std::vector<int>& sel);
	void AddOptions(Model& model, const std::vector<int>& sel);
	int OfferedTier(const std::vector<int>& sel) const;
	void AddChain(Model& model, const std::vector<int>& sel);
	void AddUpgrades(Model& model, const std::vector<int>& sel);
	void CountKinds(const std::vector<int>& sel);
	void Rebuild();
	void ChooseTier(const std::vector<int>& sel, const Model& model);
	void Tabs();
	void Grid(std::vector<Item> items);
	void Pager();
	std::string Image(const Def* def, int px, bool option);
	std::string Corner(const Def* def, int picture);
	const std::vector<std::string>* Ask(const char* kind, int def, int arg = 0);

	// Bulkhead stage 6 (KT1HudBuildBulkhead.cpp). Deck: a builder's types and submenu, or a factory's tiers and units.
	enum class Deck { Plain, Builder, Factory };
	Deck DeckKind(const Model& model) const;
	std::vector<std::pair<std::string, std::vector<Item>>> DeckRows(const Model& model, int g) const;
	void DeckTabs(const Model& model, const std::vector<int>& sel);
	void DeckGrid(const Model& model);
	bool OpenGroup(int g);
	bool TierKeys() const;                        // the original scheme's tier page stands in the submenu
	void DeckNow();                               // the work line
	std::string DeckOrders(int unit);             // a builder's waiting structures
	const Def* FirstOrder(int unit) const;        // the first structure in its orders; null: none
	std::string CellMarkup(const std::vector<Item>& items, int i, int place, const std::string& shortcut);
	void CellListeners(int first, int last);
	std::string SupportReason() const;
	void RefreshSupport();
	const Def* supportTarget = nullptr;
	int supportUnit = -1, supportCell = 0;
	Deck deck = Deck::Plain;
	int group = -1;
	std::array<bool, Core::HudBuild::GROUPS> groupUsable{};
	struct Job { int unit = 0; float share = 0, at = 0, rate = 0; bool known = false; } job;
	std::optional<std::string> lastNow;

	// card
	void ShowDetail(const Def& def, bool builder, const std::string& why, const Def* from = nullptr);
	void HideDetail();
	void HoverCell(int i);
	void PlaceCard();

	// actions
	void ClickItem(const Item& item, int button, int forced);
	void ClickOption(const Item& item, int button, int forced);
	void Upgrade(const std::string& name, bool fromCell = false);
	std::string Install(int unit, const std::string& name, bool shift, bool toggle, const std::string& confirmed = {});
	void Replace(const std::string& name);
	void ToggleRepeat();
	void TogglePause(Core::HudBuild::PauseMode mode = Core::HudBuild::PauseMode::Toggle);
	std::vector<int> PausableUnits() const;
	bool Paused(int unit) const;
	bool All(const std::vector<int>& units, bool (HudBuild::*test)(int) const) const;
	bool RepeatOn(int unit) const { return HudUnits::Repeating(L, unit); }
	void SelectionChanged();

	// queue (KT1HudBuildQueue.cpp)
	void Queue();
	std::string FactoryQueue(int factory);
	std::string CommandQueue();
	std::optional<int> CommandQueueUnit() const;
	std::string UpgradeCell(int factory, int state) const;
	bool UpgradeLocked(int factory) const;
	void QueueListeners();
	int Assisting(int factory) const;
	std::vector<std::string> Stalled(int factory);
	void Controls();
	void ClickQueue(const QueueCell& cell, int button);
	void RemoveRun(int unit, const std::vector<Run>& runs, int index, int n);
	void ClearProduction(const std::vector<int>& producers, bool keepActive = false);
	void Reorder(int unit, int from, int to);
	void Apply(int unit, const Core::HudBuild::Plan& plan);
	void DragPress(int i);
	void DragPaint(int over);
	void DragOver(int i);
	void DragEnd();
	void DragRelease();
	void DragWatch();

	// keys
	bool Live(bool blocked) const;
	void MarkKeys();
	bool Key(int key, bool ctrl, bool alt, bool shift, bool blocked);
	bool OriginalKey(int key, bool shift);
	bool UpgradeKey();                              // OR14: U upgrades the selected structures one step
	void Refuse() { Denied(); keys = Keys::Off; }   // PARITY: lua.nx2:lua/ui/game/buildmode.lua:29-33 PlayErrorSound leaves the mode
	std::vector<char> Letters(const std::vector<Item>& items) const;   // OR14: the original scheme's letter a cell
	void Number(int digit, bool shift);
	bool PickItem(int n, bool shift);
	bool OpenType(int type);
	bool OpenTier(int tier);
	void TurnPage(int d);
	void ScrollChoices(int delta);
	void Denied() { Call("WG.sound.UI", {std::string("denied")}); }
	void Cue(const char* name) { Call("WG.sound.UI", {std::string(name)}); }   // the left click and the hover are the SoundManager document cues
	bool BuildKeys();
	void NextType();

	std::string Save() const;
	void Load(const std::string& packed);
	void Layout();
	void SetTemplates();
	void Answer();
	void Answered();
	int Query(const std::string& name);

	std::optional<int> type, tier;
	int barSize = 1, firstCell = 0, lastStart = 0;
	Core::HudBuild::Usable usable{};
	int lastTierCount = 0;
	Keys keys = Keys::Off;
	bool dirty = true, textOrModal = false, shown = false, dragging = false, altReplace = false, liveShown = false, keysShown = false;
	bool detail = false, answered = false;
	const Def* cardDef = nullptr;
	bool cardBuilder = false;
	const Def* cardFrom = nullptr;
	std::string cardWhy;
	std::vector<int> lastSelection;                // sorted, as drawn
	std::vector<int> keysFor;                      // sorted, as the last selection event told it: a draw may come before that
	bool selectionKnown = false;
	std::map<int, std::map<int, int>> commanderTier;   // unit -> type -> tier
	std::map<int, int> kindCount;
	int kinds = 0;
	float progress = 0;
	std::vector<Item> cells;
	std::vector<QueueCell> queue;                      // index from 1 less one
	std::optional<std::string> lastTabs, lastTiers, lastGrid, lastQueue, lastControls;
	std::vector<Template> templates;
	bool canSaveQueue = false;
	Core::HudBuild::Upgrades upgrades;
	struct Replacement {
		std::string name;
		bool shift = false;
		std::map<int, std::string> held;
	};
	Replacement replacement;
	std::map<std::string, Core::HudBuild::Upgrades> unitUpgrades;   // leaf 17-009: by unit code, as the Abilities rule has them
	std::vector<std::string> upgradeNames;                          // the rule's names: the command unit's sorted, then the rest sorted
	Core::HudKit::UnitValues values;
	std::map<std::string, std::vector<std::string>> answers;
	std::set<std::string> asked;
	Core::HudBuild::RepeatSelect repeatSelect;
	std::map<int, float> stallSince;                   // 0 Material, 1 Power
	struct Drag {
		int from = 0, over = 0;
		std::optional<int> resumeFactory;
		std::vector<std::string> rml;
		std::vector<int> current;
	};
	std::optional<Drag> drag;
};

} // namespace KT1
