/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/KT1/Core/Registry/Switch.h"
#include "KT1HudBuild.h"
#include "../HudHost/HudDocument.h"

#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"

#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"
#include "Sim/Misc/GlobalSynced.h"

#include <algorithm>
#include <cmath>

namespace KT1 {

namespace B = Core::HudBuild;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Fmt;
using HudKit::Class;

namespace {
constexpr char NAME[] = "HudBuild";
constexpr int UPGRADE_ORDER = 39300;      // eco_upgrade.lua CMD_UPGRADE: DESIGN (order id)
constexpr int CELL_ICON = 30;             // DESIGN: a tile's icon size, dp
constexpr int PICTURE = 43;               // DESIGN: dp the longer side of a unit takes on its button (skin/hud_glass.rcss)
constexpr float QUEUE_EVERY = 0.25f;      // DESIGN: seconds, as the Lua
constexpr float CARD_GAP = 8.0f, CARD_WIDTH = 260.0f;   // DESIGN: dp, hud_build.lua PlaceCard

std::string CellId(int i) { return "bc-" + std::to_string(i); }
std::string TypeId(int t) { return std::string("bt-c") + B::TYPE_ID[t]; }
std::string TierId(int t) { return "bt-t" + std::to_string(t + 1); }
bool Upgradable(int unit) {
	for (const auto& b: U::Buttons(unit)) if (b.id == UPGRADE_ORDER && !b.disabled) return true;
	return false;
}
// CM-10: the match setup took this unit out, so no upgrade into it is offered
bool TakenOut(const Core::HudKit::Def& def) { return MatchOptionsApi::Restricted(def.id); }
std::set<std::string> InstallNames(const std::vector<U::Button>& buttons) {
	std::set<std::string> names;
	for (const auto& b: buttons)
		if (B::SlotInstall(b.id) && !b.disabled) names.insert(b.name);
	return names;
}
} // namespace

HudBuild::HudBuild(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_build.lua")) {}

void HudBuild::Attach() {
	OnClick("bp-prev", [this] { TurnPage(-1); });
	OnClick("bp-next", [this] { TurnPage(1); });
	OnClick("bp-left", [this] { ScrollChoices(-1); });
	OnClick("bp-right", [this] { ScrollChoices(1); });
	const auto scroll = [](int direction, bool full) {
		if (auto* row = HudKit::El("build-queue")) {
			const float pitch = 44.0f * HudKit::DpRatio();
			const float step = full ? std::max(pitch, std::floor(row->GetClientWidth() / pitch) * pitch) : pitch;
			row->SetScrollLeft(row->GetScrollLeft() + direction * step);
		}
	};
	OnClick("bq-prev", [scroll] { scroll(-1, true); });
	OnClick("bq-next", [scroll] { scroll(1, true); });
	OnClick("bq-left", [scroll] { scroll(-1, false); });
	OnClick("bq-right", [scroll] { scroll(1, false); });
	answers.clear();
	asked.clear();
}

void HudBuild::Taken() {
	if (drag) DragEnd();
	lastTabs.reset();
	lastTiers.reset();
	lastGrid.reset();
	lastQueue.reset();
	lastControls.reset();
	lastNow.reset();
	answers.clear();
	asked.clear();
	dirty = true;
}

// the widget's answer, or nothing yet: it is asked for and comes back in this same step
const std::vector<std::string>* HudBuild::Ask(const char* kind, int def, int arg) {
	const std::string key = std::string(kind) + ":" + std::to_string(def) + ":" + std::to_string(arg);
	const auto found = answers.find(key);
	if (found != answers.end()) return &found->second;
	if (asked.insert(key).second) Call("WG.hudNative.Ask", {std::string(NAME), key, std::string(kind), static_cast<float>(def), static_cast<float>(arg)});
	return nullptr;
}

std::vector<int> HudBuild::Producers() const {
	std::vector<int> out;
	for (const int u: M::Selection()) {
		const auto* def = U::Valid(u) ? U::Of(L, u) : nullptr;
		if (def != nullptr && def->factory) out.push_back(u);
	}
	return out;
}

bool HudBuild::CommanderSelection(const std::vector<int>& sel) const {
	bool any = false;
	for (const int u: sel) {
		const auto* def = U::Of(L, u);
		if (def == nullptr || def->options == 0) continue;
		if (!def->CommandUnit()) return false;
		any = true;
	}
	return any;
}

// test only (mod option kt1_portleavestest): cmd_values.unit_upgrades reached the panel as non-empty sets, and a unit of a code
// with a set may upgrade (17-009)
static bool PlOn(const char* leaf) { const auto v = HudMatch::ModOption("kt1_portleavestest"); return v == "1" || v == leaf; }   // test only
void HudBuild::PortLeavesTest(float dt) {
	if (testDone) return;
	if (gs->frameNum <= 0) return;   // tables arrive once the game runs
	testAge += dt;
	constexpr float AFTER = 10.0f;   // DESIGN: test seconds, the tables are sent at start
	if (testAge < AFTER) return;
	testDone = true;
	if (PlOn("17-015")) {   // option buildstrategic makes the strategic icon on a build cell bigger, and small again
		const auto team = HudUnits::OfTeam(HudMatch::MyTeam());
		const auto* def = team.empty() ? nullptr : U::Of(L, team.front());
		const auto before = Profile("buildstrategic");
		SetProfile("buildstrategic", true);
		const std::string on = Corner(def, PICTURE);
		SetProfile("buildstrategic", false);
		const std::string off = Corner(def, PICTURE);
		SetProfile("buildstrategic", before);
		const bool ok = on.find("cico big") != std::string::npos && off.find("cico\"") != std::string::npos;
		LOG("[PL17] 17-015 build strategic icon %s", ok ? "ok" : "FAIL");
	}
	if (!PlOn("17-009")) return;
	bool ok = !unitUpgrades.empty();
	for (const auto& [code, set]: unitUpgrades) ok = ok && !set.all.empty();
	int deputies = 0;
	for (const int u: HudUnits::OfTeam(HudMatch::MyTeam())) {
		const auto* def = U::Of(L, u);
		if (def != nullptr && !def->CommandUnit() && !SetOf(u).all.empty()) ok = ok && CanUpgrade({u}) && ++deputies > 0;
	}
	LOG("[PL17] 17-009 unit upgrade sets %s (%d codes, %d deputies)", ok ? "ok" : "FAIL", static_cast<int>(unitUpgrades.size()), deputies);
}
bool HudBuild::CanUpgrade(const std::vector<int>& sel) const {   // one upgradable unit type (RE UI-204; leaf 17-009: deputies too)
	if (sel.empty()) return false;
	const auto* first = U::Of(L, sel.front());
	if (first == nullptr || SetOf(sel.front()).all.empty()) return false;
	return std::all_of(sel.begin(), sel.end(), [&](int u) { return U::Of(L, u) == first; });
}
const Core::HudBuild::Upgrades& HudBuild::SetOf(int unit) const {
	static const Core::HudBuild::Upgrades NONE;
	const auto* def = U::Of(L, unit);
	if (def == nullptr) return NONE;
	const bool command = def->CommandUnit();
	const auto found = unitUpgrades.find(def->Param(command ? "parity_code" : "eco_code"));
	if (found != unitUpgrades.end()) return found->second;
	return command ? upgrades : NONE;
}
void HudBuild::NameUpgrades() {   // as gamedata/kt1/abilities.lua orders names: a slot rules param is a place in it
	upgradeNames.clear();
	for (const auto& u: upgrades.all) upgradeNames.push_back(u.name);
	std::set<std::string> extra;
	for (const auto& entry: unitUpgrades)
		for (const auto& u: entry.second.all) if (upgrades.Find(u.name) == nullptr) extra.insert(u.name);
	upgradeNames.insert(upgradeNames.end(), extra.begin(), extra.end());
}
std::string HudBuild::Installed(int unit, const std::string& slot) const {
	const int i = static_cast<int>(M::Float(U::Param(L, unit, "cmd_slot_" + slot), 0.0f));
	return i > 0 && i <= static_cast<int>(upgradeNames.size()) ? upgradeNames[i - 1] : std::string();
}
B::UpgradeQueue HudBuild::Queued(int unit) const {
	B::UpgradeQueue out;
	const auto& set = SetOf(unit);
	for (const auto& o: U::Orders(L, unit)) out.Observe(o.id, set, upgradeNames);
	return out;
}

int HudBuild::OfferedTier(const std::vector<int>& sel) const {   // REQ CMD-008 v5 R2: ENG2/ENG3 installed or queued
	if (!CommanderSelection(sel)) return B::SUPER;
	int tier = B::T1;
	for (const int unit: sel) {
		const auto* def = U::Of(L, unit);
		if (def == nullptr || !def->CommandUnit() || def->options == 0) continue;
		const auto& set = SetOf(unit);
		if (!set.Find("ENG2")) return B::SUPER;
		const auto queue = Queued(unit);
		const auto has = [&](const char* name) {
			const auto* u = set.Find(name);
			return u != nullptr && queue.Has(*u, Installed(unit, u->slot));
		};
		// The menu is the union of what selected builders can build (owner Q6).
		if (has("ENG3")) return B::SUPER;
		if (has("ENG2")) tier = B::T2;
	}
	return tier;
}

void HudBuild::AddOptions(Model& model, const std::vector<int>& sel) {
	std::vector<Item> items;
	const int offered = OfferedTier(sel);
	const bool restricted = ProfileIs("showrestricted", true);
	// leaf 17-221: a selection of factories alone lists the next factory on the tab one tier lower; a mixed selection
	// splits plainly by tier. DESIGN: the rule is on the tab only, what is offered stays as REQ CMD-008 sets it
	const bool factoryOnly = !sel.empty() && Producers().size() == sel.size();
	for (const auto& b: U::ActiveButtons(true)) {
		const auto* def = b.id < 0 ? U::Find(-b.id) : nullptr;
		if (def == nullptr) continue;
		if (offered < B::SUPER && B::CommanderSuite(*def) > offered) continue;   // REQ CMD-008 v5 R2: next tier once its upgrade is queued
		if (B::HiddenOption(b.disabled, b.tooltip, restricted)) continue;
		Item it;
		it.def = def;
		it.builder = true;
		it.label = def->title;
		if (b.disabled) it.why = b.tooltip.empty() ? "Unavailable" : b.tooltip;
		items.push_back(std::move(it));
	}
	std::vector<const Def*> defs;
	for (const auto& it: items) defs.push_back(it.def);
	const bool split = B::SplitDomains(defs);
	std::sort(items.begin(), items.end(), [&](const Item& a, const Item& b) { return B::Before(*a.def, *b.def, split); });
	std::map<int, int> queued;
	if (const auto producers = Producers(); !producers.empty())
		for (const auto& run: Runs(producers.front())) queued[run.def] += static_cast<int>(run.tags.size());
	for (auto& it: items) {
		it.count = queued[it.def->id];
		const int tab = B::OptionTab(*it.def, factoryOnly);
		auto& list = model[B::BUILD][tab];
		list.push_back(std::move(it));
	}
}

void HudBuild::AddChain(Model& model, const std::vector<int>& sel) {
	if (sel.empty()) return;
	const bool single = ProfileString("upgradechain") == "ours";
	const auto* lead = U::Of(L, sel.front());
	const bool builderLed = lead != nullptr && (lead->factory || (lead->builder && lead->options > 0));
	const bool factoryOnly = builderLed && lead->factory && Producers().size() == sel.size();
	std::set<int> sources, targets;
	for (const int unit: sel) {
		const auto* def = U::Of(L, unit);
		if (def == nullptr || sources.contains(def->id) || (!single && !def->params.contains("eco_upgrade_to")) || !Upgradable(unit)) continue;
		sources.insert(def->id);
		if (single && def->Param("eco_support_to").empty()) {
			if (const auto* next = U::Named(def->Param("eco_upgrade_to")); next != nullptr && TakenOut(*next)) continue;
			Item it;
			it.kind = Item::Kind::TierUp;
			it.label = "Upgrade";
			model[B::BUILD][builderLed ? B::MenuTier(*def) : B::T1].push_back(std::move(it));
			return;
		}
		// UI-247, UI-248: show every distinct reachable step, once per selection.
		for (const auto* step: B::UpgradeChain(*def, U::Named, TakenOut)) {
			if (!B::StepOffered(*def, *step) || !targets.insert(step->id).second) continue;
			const int tab = B::UpgradeTab(*step, factoryOnly, builderLed);
			if (!def->factory) {
				Item arrow;
				arrow.kind = Item::Kind::Arrow;
				arrow.label = ">";
				model[B::BUILD][tab].push_back(std::move(arrow));
			}
			Item it;
			it.kind = Item::Kind::Step;
			it.def = step;
			it.label = step->title;
			model[B::BUILD][tab].push_back(std::move(it));
		}
	}
}

std::string HudBuild::LockedWhy(const std::vector<int>& sel, const std::string& name) const {
	std::string first;
	for (const int unit: sel) {
		const auto& set = SetOf(unit);
		const auto* u = set.Find(name);
		const auto needs = u == nullptr ? std::string() : set.Locked(name, Installed(unit, u->slot));
		if (needs.empty()) return {};
		if (first.empty()) first = needs;
	}
	return first.empty() ? std::string() : "Locked: needs " + Core::HudOrders::UpgradeName(first, HudData::Plain) + " first";
}

void HudBuild::AddUpgrades(Model& model, const std::vector<int>& sel) {
	if (!CanUpgrade(sel)) return;
	const auto queued = Queued(sel.front());
	const auto offered = InstallNames(U::Buttons(sel.front()));
	const auto& set = SetOf(sel.front());
	for (size_t slotIndex = 0; slotIndex < B::SLOT_NAMES.size(); ++slotIndex) {
		const char* slot = B::SLOT_NAMES[slotIndex];
		const auto installed = Installed(sel.front(), slot);
		for (const auto& name: set.Listed(slot)) {
			if (!set.Offered(name, offered)) continue;
			Item it;
			it.kind = Item::Kind::Upgrade;
			it.name = name;
			it.why = LockedWhy(sel, name);
			if (it.why.empty() && sel.size() == 1 && set.Conflict(name, queued.pending)) it.why = "Upgrade already queued in this slot";
			it.label = name + (queued.pending.contains(name) ? " (queued)" : installed == name ? " (installed)" : "");
			model[B::UPGRADES][slotIndex].push_back(std::move(it));
		}
	}
}

HudBuild::Model HudBuild::MenuModel(const std::vector<int>& sel) {
	Model model;
	AddOptions(model, sel);
	AddChain(model, sel);
	const bool builder = std::any_of(model[B::BUILD].begin(), model[B::BUILD].end(), [](const auto& choices) { return !choices.empty(); });
	for (size_t i = 0; builder && i < templates.size(); ++i) {
		Item it;
		it.kind = Item::Kind::Template;
		it.label = templates[i].label;
		it.count = templates[i].count;
		it.def = templates[i].icon > 0 ? U::Find(templates[i].icon) : nullptr;
		it.builder = it.def != nullptr;
		it.index = static_cast<int>(i) + 1;
		model[B::BUILD][B::TEMPLATES].push_back(std::move(it));
	}
	AddUpgrades(model, sel);
	return model;
}

// the builder kinds of the selection and what each can build (owner Q6)
void HudBuild::CountKinds(const std::vector<int>& sel) {
	kindCount.clear();
	kinds = 0;
	std::set<const Def*> seen;
	for (const int u: sel) {
		const auto* def = U::Of(L, u);
		if (def == nullptr || !seen.insert(def).second) continue;
		std::set<int> options;
		for (const auto& b: U::Buttons(u)) if (b.id < 0) options.insert(-b.id);
		kinds += !options.empty();
		for (const int id: options) ++kindCount[id];
	}
}

void HudBuild::ChooseTier(const std::vector<int>& sel, const Model& model) {
	const bool commander = CommanderSelection(sel);
	const auto before = type;
	const int count = type ? B::TierCount(usable, *type) : 0;
	// UI-210: keep templates open while available construction tiers change.
	if (count != lastTierCount && tier != B::TEMPLATES) {
		tier.reset();
		firstCell = 0;
	}
	if (!tier) {
		const auto ty = B::Pick(usable, type, std::nullopt).type;
		std::optional<int> remembered;
		if (commander && ty) {
			const auto unit = commanderTier.find(sel.front());
			if (unit != commanderTier.end() && unit->second.contains(*ty)) remembered = unit->second[*ty];
		}
		tier = B::StartTier(usable, ty, commander, remembered);
		// An upgrade chain can reach one tab above production. Keep it accessible
		// without opening a newly selected plant on a page of upgrades alone.
		if (!tier && ty == B::BUILD && !sel.empty() && (deck == Deck::Factory || Producers().size() == sel.size())) {
			for (int t = B::T3; t >= B::T1; --t) {
				const auto& row = model[B::BUILD][t];
				if (std::any_of(row.begin(), row.end(), [](const Item& i) { return i.kind == Item::Kind::Option; })) {
					tier = t;
					break;
				}
			}
		}
	}
	const auto pick = B::Pick(usable, type, tier);
	type = pick.type;
	tier = pick.tier;
	if (commander && type == B::BUILD && tier && tier != B::TEMPLATES) for (const int u: sel) commanderTier[u][*type] = *tier;
	lastTierCount = type ? B::TierCount(usable, *type) : 0;
	if (before != type) firstCell = 0;
}

// Only the one offered support conversion on a homogeneous Bulkhead factory deck.
std::string HudBuild::SupportReason() const {
	const auto blocked = U::SupportNeedsHQ(L, supportUnit, supportTarget->id);
	if (!blocked.has_value()) return "Cannot verify factory upgrade";
	if (!*blocked) return {};
	return B::MenuTier(*supportTarget) == B::T3 ? "Needs a matching T3 factory HQ" : "Needs a matching T2 or T3 factory HQ";
}

// Keep the grid and its live press targets intact when only this dependency changes.
void HudBuild::RefreshSupport() {
	if (supportTarget == nullptr) return;
	if (supportCell == 0) {
		return;
	}
	auto& it = cells[supportCell - 1];
	it.why = SupportReason();
	Class(CellId(supportCell), "off", !it.why.empty());
	if (detail && cardDef == supportTarget && cardFrom != nullptr && cardWhy != it.why) HoverCell(supportCell);
}

void HudBuild::Rebuild() {
	dirty = false;
	if (supportCell != 0) Class(CellId(supportCell), "off", false);
	supportTarget = nullptr;
	supportCell = 0;
	supportUnit = -1;
	const auto sel = M::Selection();
	const bool any = !sel.empty() && !M::Spectating();   // observers never see these panels (INT-09, L2)
	Call("WG.hudBuildData.Templates");
	shown = any;
	Show("build", shown);
	Class("hud", "bottom-cluster", shown);
	if (!shown) {
		usable = {};
		type.reset();
		tier.reset();
		if (auto* row = HudKit::El("build-queue")) row->SetScrollLeft(0);
		HideDetail();
		keys = Keys::Off;
		selectionKnown = false;
		group = -1;
		return;
	}
	auto model = MenuModel(sel);
	deck = Bulkhead() ? DeckKind(model) : Deck::Plain;
	if (deck == Deck::Factory) {
		// The upgrade is a tile of its own; a tier's button only opens that tier (owner 2027-01-01).
		const auto producers = Producers();
		const auto* source = U::Of(L, producers.front());
		const bool same = source != nullptr && std::all_of(producers.begin(), producers.end(), [&](int u) { return U::Of(L, u) == source; });
		const auto* next = same ? U::Named(source->Param("eco_upgrade_to")) : nullptr;
		const auto* support = same ? U::Named(source->Param("eco_support_to")) : nullptr;
		for (int tr = B::T1; tr < B::TEMPLATES; ++tr)
			std::erase_if(model[B::BUILD][tr], [&](const Item& it) {
				if (it.kind != Item::Kind::Step && it.kind != Item::Kind::TierUp && it.kind != Item::Kind::Arrow) return false;
				if (it.kind == Item::Kind::Step && it.def != nullptr && !it.def->factory) return false;   // another selected structure's own upgrade
				if (it.kind == Item::Kind::Arrow) return true;
				if (support != nullptr && it.def == support) supportTarget = support;
				if (next != nullptr && (it.def == next || it.kind == Item::Kind::TierUp) && next->Param("eco_code").find("-SFAC-") != std::string::npos) supportTarget = next;
				return false;
			});
		// the next factory first, so that it is never on the second page
		for (int tr = B::T1; tr < B::TEMPLATES; ++tr)
			std::stable_partition(model[B::BUILD][tr].begin(), model[B::BUILD][tr].end(), [&](const Item& it) {
				return it.kind == Item::Kind::TierUp || (it.kind == Item::Kind::Step && it.def != supportTarget);
			});
		if (supportTarget != nullptr) {
			const auto unit = std::find_if(producers.begin(), producers.end(), Upgradable);
			if (unit != producers.end()) supportUnit = *unit;
		}
	}
	for (int ty = 0; ty < B::TYPES; ++ty)
		for (int tr = 0; tr < B::TIERS; ++tr) usable[ty][tr] = static_cast<int>(model[ty][tr].size());
	usable[B::SELECTION][0] = static_cast<int>(sel.size());
	auto chosen = sel;
	std::sort(chosen.begin(), chosen.end());
	const bool changed = selectionKnown && chosen != lastSelection;
	if (changed) HideDetail();
	// a lost unit closes nothing, as it ends no armed order (KeepArmed)
	const bool kept = selectionKnown && Core::Input::KeepArmed(lastSelection, chosen);
	lastSelection = std::move(chosen);
	if (!kept) {
		HideDetail();
		if (auto* row = HudKit::El("build-queue")) row->SetScrollLeft(0);
		selectionKnown = true;
		tier.reset();
		type.reset();
		firstCell = 0;
		group = -1;
	}
	CountKinds(sel);                              // each time: an upgrading factory gains options while it stays selected
	if (deck == Deck::Builder && type == B::UPGRADES) {   // Tab and hudBuild.SetCategory reach the slots as a type
		type = B::BUILD;
		group = B::SLOTS;
	}
	// a lost unit may take a tier along: the open one stays while it has something, else its letters go with it
	const bool lost = kept && changed;
	const auto open = tier;
	if (lost && type && tier && usable[*type][*tier] > 0) lastTierCount = B::TierCount(usable, *type);
	ChooseTier(sel, model);
	if (lost && open && tier != open && group < 0 && keys == Keys::Items) keys = deck == Deck::Factory ? Keys::Off : TierKeys() ? Keys::Tiers : Keys::Types;
	if (deck == Deck::Builder && type != B::SELECTION) type = B::BUILD;
	// Bulkhead (the mock-up): an army or buildings that make nothing show their types alone; an upgrade is a tile of the orders
	const bool typesOnly = Bulkhead() && deck == Deck::Plain && Producers().empty() && !B::TypeUsable(usable, B::UPGRADES);
	if (typesOnly) type = B::SELECTION;
	Class("build", "deck-types", typesOnly);
	Class("build", "deck-build", deck == Deck::Builder);
	Class("build", "deck-factory", deck == Deck::Factory);
	if (deck != Deck::Plain) DeckTabs(model, sel);
	else Tabs();
	const bool selection = type == B::SELECTION;
	Class("build", "show-selection", selection);
	const bool queueVisible = !selection && (deck != Deck::Plain
		|| (B::SingleQueue(sel.size()) && (!Producers().empty() || CommandQueueUnit().has_value())));
	Class("build-queue", "hidden", !queueVisible);
	Class("queue-pager", "hidden", !queueVisible);
	Class("build-foot", "hidden", !queueVisible && PausableUnits().empty());
	Controls();
	if (selection) {
		keys = Keys::Off;
		cells.clear();
		firstCell = lastStart = 0;
		Pager();
		Class("build", "sub-open", false);
		Queue();
		return;
	}
	if (deck == Deck::Builder) DeckGrid(model);
	else {
		Class("build", "sub-open", false);
		if (type && tier) Grid(std::move(model[*type][*tier]));
		if (supportTarget != nullptr && type == B::BUILD && tier) {
			for (int i = firstCell; i < static_cast<int>(cells.size()) && i < firstCell + barSize; ++i) {
				if (cells[i].kind != Item::Kind::Step || cells[i].def != supportTarget) continue;
				supportCell = i + 1;
				RefreshSupport();
				break;
			}
		}
	}
	Queue();
}

// the tabs are rewritten only when the markup changes (FAC-03: a press must land on a live element)
void HudBuild::Tabs() {
	std::string types, tiers;
	for (int t = 0; t < B::TYPES; ++t) {
		const bool can = B::TypeUsable(usable, t);
		const char* reason = t == B::BUILD ? "No construction options for this selection" : "Select a unit with upgrade slots";
		types += B::Tab(TypeId(t), t == type, can, B::TYPE_LABEL[t], can ? "Cycle views with Tab" : reason);
	}
	const bool slots = type == B::UPGRADES, factories = !M::Selection().empty() && Producers().size() == M::Selection().size();
	const int count = slots ? static_cast<int>(B::SLOT_LABEL.size()) : int(B::TIERS);
	for (int t = 0; type != B::SELECTION && t < count; ++t) {
		const bool can = type && usable[*type][t] > 0;
		const char* reason = slots ? "No upgrades in this slot" : t == B::TEMPLATES ? "No saved templates"
			: factories && t <= B::T3 ? "Upgrade the factory first" : "No options at this tier";
		tiers += B::Tab(TierId(t), t == tier, can, slots ? B::SLOT_LABEL[t] : B::TIER_LABEL[t], can ? nullptr : reason);
	}
	const auto set = [](const char* id, std::optional<std::string>& last, const std::string& rml) {
		auto* e = HudKit::El(id);
		if (e == nullptr || (last == rml && e->GetFirstChild() != nullptr)) return false;
		last = rml;
		e->SetInnerRML(rml);
		return true;
	};
	if (set("build-tabs", lastTabs, types)) {
		for (int t = 0; t < B::TYPES; ++t) OnClick(TypeId(t), [this, t] { OpenType(t); });
	}
	if (!set("build-tierbar", lastTiers, tiers)) return;
	for (int t = 0; type != B::SELECTION && t < count; ++t) {
		OnClick(TierId(t), [this, t] { OpenTier(t); });
		if (!slots) continue;
		On(TierId(t), "mouseover", [this, t](const Rml::Dictionary&) {
			const auto sel = M::Selection();
			if (sel.size() != 1 || type != B::UPGRADES) return;
			const auto held = Installed(sel.front(), B::SLOT_NAMES[t]);
			if (held.empty()) return;
			ShowUpgrade(held, true);
			PlaceCard();
		});
		On(TierId(t), "mouseout", [this](const Rml::Dictionary&) { HideDetail(); });
	}
}

void HudBuild::Pager() {
	Class("build-pager", "hidden", type == B::SELECTION);
	for (const char* id: {"bp-prev", "bp-left"}) Class(id, "disabled", firstCell == 0);
	for (const char* id: {"bp-next", "bp-right"}) Class(id, "disabled", firstCell >= lastStart);
}

// the strategic icon in the corner of a unit's picture; none where the icon itself stands in for a missing picture
std::string HudBuild::Corner(const Def* def, int picture) {
	if (def == nullptr || !U::FileExists("unitpics/" + def->name + ".png")) return {};
	return HudIcons::Corner(def->id, picture, Core::Front::StrategicLevel(ProfileChoice("buildstrategic")), Bulkhead());
}
// a build option's render (unitpics/), else its icon
std::string HudBuild::Image(const Def* def, int px, bool option) {
	if (def == nullptr) return {};
	if (option) {
		const std::string path = "unitpics/" + def->name + ".png";
		if (U::FileExists(path)) return "<img class=\"bicon pic\" src=\"../../" + path + "\"/>";
	}
	const auto lex = HudIcons::Lexicon(def->id, px);
	return lex.empty() ? HudIcons::Image(def->id, "class=\"bicon\"") : "<div class=\"bicon\">" + lex + "</div>";
}

// OR14: each item's own letter from gamedata/build_letters, else the first free one (Core/HudBuild/Menu.h OriginalLetters)
std::vector<char> HudBuild::Letters(const std::vector<Item>& items) const {
	const auto* table = HudData::Table("gamedata/build_letters");
	std::vector<char> fixed;
	fixed.reserve(items.size());
	const auto sel = M::Selection();
	const auto* lead = sel.empty() ? nullptr : U::Of(L, sel.front());
	const auto* next = lead == nullptr ? nullptr : U::Named(lead->Param("eco_upgrade_to"));
	for (const auto& it: items) {
		char c = it.kind == Item::Kind::Arrow ? B::NO_LETTER : 0;
		const auto* row = table != nullptr && it.def != nullptr && it.kind == Item::Kind::Option ? table->Find(it.def->name) : nullptr;
		const auto* letter = row == nullptr ? nullptr : row->Find("letter");
		if (letter != nullptr && !letter->text.empty()) c = letter->text[0];
		if (it.kind == Item::Kind::TierUp || (it.kind == Item::Kind::Step && it.def == next)) c = B::UPGRADE_LETTER;
		fixed.push_back(c);
	}
	return B::OriginalLetters(fixed);
}

// PARITY: lua.nx2:lua/ui/game/buildmode.lua:88-95 (OR14): U orders the next step of the selected structures behind their orders
bool HudBuild::UpgradeKey() {
	std::vector<int> structures;
	const U::Def* next = nullptr;
	for (const int u: M::Selection()) {
		const auto* source = U::Of(L, u);
		if (source == nullptr || !Upgradable(u)) continue;
		next = U::Named(source->Param("eco_upgrade_to"));
		if (next == nullptr || TakenOut(*next)) return false;
		if (next == supportTarget && U::SupportNeedsHQ(L, u, next->id).value_or(true)) return false;
		structures.push_back(u);
	}
	if (structures.empty()) return false;
	U::Give(L, structures, UPGRADE_ORDER, {static_cast<float>(next->id)}, U::SHIFT);
	dirty = true;
	return true;
}

void HudBuild::Grid(std::vector<Item> items) {
	const int total = static_cast<int>(items.size());
	lastStart = std::max(0, total - barSize);
	firstCell = std::clamp(firstCell, 0, lastStart);
	const int first = firstCell + 1, last = std::min(total, firstCell + barSize);
	Pager();
	std::string rml;
	const bool original = ProfileString("buildkeyscheme") != "ours";
	const auto letters = original ? Letters(items) : std::vector<char>{};
	for (int k = 1; k <= barSize; ++k) {
		const int i = first + k - 1;
		if (i > last) {
			rml += B::CellRml(B::Cell{}, i, k);
			continue;
		}
		const auto shortcut = !original ? B::Shortcut(k, false) : letters[i - 1] == 0 ? std::string() : std::string(1, static_cast<char>(letters[i - 1] - 'a' + 'A'));
		rml += CellMarkup(items, i, k, shortcut);
	}
	cells = std::move(items);
	if (lastGrid == rml) return;
	HideDetail();
	lastGrid = rml;
	if (auto* e = HudKit::El("build-grid")) e->SetInnerRML(rml);
	CellListeners(first, last);
}

void HudBuild::CellListeners(int first, int last) {
	for (int i = first; i <= last; ++i) {
		// BLD-007 v5 D: the left button acts on the release over the same cell (click), so a press dragged away, onto the queue, queues
		// nothing; the other buttons act on the press as before (RmlUi sends click for the left button only)
		On(CellId(i), "mousedown", [this, i](const Rml::Dictionary& parameters) {
			const int button = Rml::Get<int>(parameters, "button", 0);
			if (button != 0 && i <= static_cast<int>(cells.size())) ClickItem(Item(cells[i - 1]), button, 0);
		});
		On(CellId(i), "click", [this, i](const Rml::Dictionary&) {
			if (i <= static_cast<int>(cells.size())) ClickItem(Item(cells[i - 1]), 0, 0);
		});
		On(CellId(i), "mouseover", [this, i](const Rml::Dictionary&) { HoverCell(i); });
		On(CellId(i), "mouseout", [this](const Rml::Dictionary&) { HideDetail(); });
	}
}

std::string HudBuild::CellMarkup(const std::vector<Item>& items, int i, int place, const std::string& shortcut) {
	const auto& it = items[i - 1];
	const bool keyLetters = ProfileIs("keyletters", true);   // leaf 17-081: the option (values [true, false], default false)
	B::Cell c;
	c.empty = false;
	c.shortcut = shortcut;
	c.off = !it.why.empty();
	c.divider = it.kind == Item::Kind::Arrow;
	c.option = it.builder && it.def != nullptr;
	c.count = it.count;
	c.label = it.label;
	const bool step = it.kind == Item::Kind::Step;
	c.image = Image(it.def, CELL_ICON, it.builder || step);
	if (it.kind == Item::Kind::Option || step) c.corner = Corner(it.def, PICTURE);   // PARITY:UI20 a template's icon has none
	if (it.kind == Item::Kind::Upgrade) {
		const auto icon = Core::HudOrders::InstallIcon(Core::HudKit::Lower(it.name));
		c.image = "<div class=\"ti ic-" + icon + "\"></div><div class=\"plabel\">" + Core::HudKit::Esc(it.label) + "</div>";
	}
	c.tpl = it.kind == Item::Kind::Template;
	if (c.tpl) {   // option tplnamecut, a whole number of characters; empty: 0
		c.showName = ProfileIs("tplnames", true);
		const auto cut = ProfileString("tplnamecut");
		c.nameCut = cut.empty() ? 0 : std::max(0, std::atoi(cut.c_str()));
	}
	if (keyLetters && it.builder && it.def != nullptr && it.kind == Item::Kind::Option)   // leaf 17-081: UI-T5's option
		if (const auto* key = Ask("key", it.def->id)) if (!key->front().empty()) {
			c.letter = key->front();
			for (auto& ch: c.letter) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
		}
	if (it.def != nullptr) {
		const auto n = kindCount.find(it.def->id);
		c.some = n != kindCount.end() && n->second < kinds;
	}
	return B::CellRml(c, i, place);
}

void HudBuild::HoverCell(int i) {
	if (hidden || i < 1 || i > static_cast<int>(cells.size())) return HideDetail();
	if (cells[i - 1].kind == Item::Kind::Upgrade) {
		ShowUpgrade(cells[i - 1].name);
		PlaceCard();
		return;
	}
	if (cells[i - 1].kind == Item::Kind::TierUp || cells[i - 1].kind == Item::Kind::Step) {
		// the structure's upgrade: the target's card, its cost and time less the source's (buildcard-upgrade-cost)
		const auto& it = cells[i - 1];
		for (const int u: M::Selection()) {
			const auto* source = U::Of(L, u);
			if (source == nullptr || !Upgradable(u)) continue;
			const Def* target = it.def;
			if (target == nullptr) target = U::Named(source->Param("eco_upgrade_to"));
			else {
				const auto chain = B::UpgradeChain(*source, U::Named);
				if (std::find(chain.begin(), chain.end(), target) == chain.end()) continue;
			}
			if (target == nullptr) continue;
			ShowDetail(*target, true, it.why, source);
			PlaceCard();
			return;
		}
		return HideDetail();
	}
	if (cells[i - 1].def == nullptr) return HideDetail();
	const auto it = cells[i - 1];
	ShowDetail(*it.def, it.builder, it.why);
	PlaceCard();
}

float HudBuild::BuilderRate(int unit) const {
	const auto* d = U::Of(L, unit);
	if (d == nullptr) return 0.0f;
	const auto& set = SetOf(unit);
	if (!set.all.empty()) {
		for (const char* slot: B::SLOT_NAMES) {
			const auto* upgrade = set.Find(Installed(unit, slot));
			if (upgrade != nullptr && upgrade->rate > 0.0f) return upgrade->rate;
		}
	}
	return d->buildSpeed;
}

void HudBuild::ShowDetail(const Def& def, bool builder, const std::string& why, const Def* from) {
	B::CardContext c;
	c.builder = builder;
	c.from = from;
	c.armament = !ProfileIs("armamentbuild", false);
	c.why = why;
	c.values = values;
	c.description = HudData::UnitText(def.name, "desc");
	c.name = HudData::UnitName(def.name, def.title);
	c.callSign = HudData::CallSignLine(def.name);
	c.armourKind = Core::HudKit::ArmourClass(def);
	c.armourLine = Core::HudKit::ArmourLine(HudData::ArmourMults(c.armourKind));
	c.presetUpgrades = Core::HudOrders::UpgradeNames(def.Param("cmd_preset"), HudData::Plain);
	c.tr = [](const std::string& key, const Core::HudKit::TextArgs& args) { return HudData::T(key, args); };
	if (const auto up = def.Param("eco_upgrade_to"); !up.empty()) {
		c.upgradeTitle = HudData::UnitText(up, "name");
		if (c.upgradeTitle.empty()) c.upgradeTitle = up;
	}
	const auto mode = ProfileString("buildcard");
	if (!mode.empty()) c.mode = mode;
	if (builder) {
		// The grid is a union. A faster selected unit may not offer the hovered build order.
		for (const int u: M::Selection()) {
			const float rate = BuilderRate(u);
			const bool can = from != nullptr ? U::Of(L, u) == from : U::HasButton(L, u, -def.id);   // an upgrade: the structure's own rate
			if (rate > c.buildSpeed && can) c.buildSpeed = rate;
		}
		if (const auto* key = Ask("key", def.id)) c.key = key->front();
		const auto n = kindCount.find(def.id);
		c.some = n == kindCount.end() ? 0 : n->second;
		c.of = kinds;
	}
	const auto rml = B::Card(def, c);
	if (hidden || rml.empty()) return HideDetail();
	cardDef = &def;
	cardBuilder = builder;
	cardFrom = from;
	cardWhy = why;
	if (auto* e = HudKit::El("detail")) e->SetInnerRML(rml);
	detail = true;
	Class("hud", "build-detail", true);
	Show("detail", true);
	Call("WG.hud.emit", {std::string("detail"), true});
	Call("WG.hudBuildData.Detail", {static_cast<float>(def.id), builder});
}
void HudBuild::ShowUpgrade(const std::string& name, bool slotTab) {   // UI-171
	const auto sel = M::Selection();
	const auto* u = sel.empty() ? nullptr : SetOf(sel.front()).Find(name);
	if (u == nullptr) return HideDetail();
	float speed = 0.0f;
	for (const int unit: sel) speed = std::max(speed, BuilderRate(unit));
	const bool removal = !slotTab && std::all_of(sel.begin(), sel.end(), [&](int unit) {
		return Installed(unit, u->slot) == name && !Queued(unit).cleared.contains(u->slot);
	});
	auto mode = ProfileString("buildcard");
	if (mode.empty()) mode = "full";
	const auto rml = Core::HudBuild::UpgradeCard(*u, removal, speed, mode, removal || slotTab ? std::string() : LockedWhy(sel, name));
	if (hidden || rml.empty()) return HideDetail();
	if (cardDef != nullptr) Call("WG.hudBuildData.Detail");
	cardDef = nullptr;
	if (auto* e = HudKit::El("detail")) e->SetInnerRML(rml);
	detail = true;
	Class("hud", "build-detail", true);
	Show("detail", true);
	Call("WG.hud.emit", {std::string("detail"), true});
}
void HudBuild::HideDetail() {
	if (!detail) return;
	detail = false;
	Class("hud", "build-detail", false);
	cardDef = nullptr;
	Call("WG.hudBuildData.Detail");
	Show("detail", false);
	Call("WG.hud.emit", {std::string("detail"), false});
}
// Keep build details above the strip and clear of the queue.
void HudBuild::PlaceCard() {
	auto* card = HudKit::El("detail");
	auto* menu = HudKit::El("build");
	if (card == nullptr || menu == nullptr) return;
	const float ratio = HudKit::DpRatio();
	const auto view = HudKit::ViewSize();
	const float left = menu->GetAbsoluteLeft();
	HudKit::Style(*card, "left", Fmt("%dpx", static_cast<int>(std::floor(std::max(0.0f, std::min(view.width - CARD_WIDTH * ratio, left))))));
	float top = menu->GetAbsoluteTop();
	if (auto* grid = HudKit::El("build-grid"); grid != nullptr && menu->IsClassSet("sub-open")) top = std::min(top, grid->GetAbsoluteTop());
	HudKit::Style(*card, "bottom", Fmt("%dpx", static_cast<int>(std::floor(view.height - top + CARD_GAP * ratio))));
}

void HudBuild::ClickItem(const Item& it, int button, int forced) {
	if (drag || !B::QueueButton(button)) return;
	const unsigned char option = button == 1 ? U::RIGHT : U::NONE;
	std::vector<int> structures;
	switch (it.kind) {
		case Item::Kind::Option: ClickOption(it, button, forced); return;
		case Item::Kind::Template: Call("WG.hudBuildData.Template", {static_cast<float>(it.index), static_cast<float>(button)}); return;
		case Item::Kind::Upgrade: if (it.why.empty() && button == 0) Upgrade(it.name, true); return;
		case Item::Kind::Arrow: return;
		case Item::Kind::TierUp:
		case Item::Kind::Step: {
			if (button != 1 && supportTarget != nullptr && !it.why.empty()) { Denied(); return; }
			const bool replace = button != 1 && U::Keys().alt;
			for (const int u: M::Selection()) {
				const auto* source = U::Of(L, u);
				if (source == nullptr || !Upgradable(u)) continue;
				if (it.def != nullptr) {
					const auto chain = B::UpgradeChain(*source, U::Named);
					if (std::find(chain.begin(), chain.end(), it.def) == chain.end()) continue;
				}
				if (!replace && button != 1 && supportTarget != nullptr && (it.def == supportTarget || it.kind == Item::Kind::TierUp)
					&& U::SupportNeedsHQ(L, u, supportTarget->id).value_or(true)) {
					dirty = true;
					Denied();
					return;
				}
				// Alt removes production in a separate command. Check each support target before any reset.
				if (replace && source->factory) {
					const auto* target = it.def != nullptr ? it.def : U::Named(source->Param("eco_upgrade_to"));
					if (target == nullptr) return;
					// A non-immediate plant with a native task ignores another left upgrade, even with Shift.
					// Check the offered source before clearing any producer, including while the task waits.
					if (source->Param("plant") == "1" && source->Param("eco_immediate_upgrade") != "1"
						&& !M::Spectating() && U::Valid(u) && EcoFrameApi::Upgrading(u)) {
						const char* reason = "Factory upgrade already in progress";
						LOG("[HUD] %s", reason);
						ShowDetail(*target, true, reason, source);
						return;
					}
					if (target->Param("eco_code").find("-SFAC-") != std::string::npos) {
						const auto blocked = U::SupportNeedsHQ(L, u, target->id);
						if (blocked.value_or(true)) {
							const char* reason = blocked.has_value() ? "Needs a matching factory headquarters" : "Cannot verify factory upgrade";
							LOG("[HUD] %s", reason);
							ShowDetail(*target, true, reason, source);
							return;
						}
					} else {
						// The factory's own progress: the product on its pad is separate.
						const auto factory = U::Seen(u);
						if (const char* reason = B::AltUpgradeRefusal(source->Param("ord_queue_unbuilt") == "1",
								factory.hasBuild ? std::optional<float>(factory.build) : std::nullopt)) {
							LOG("[HUD] %s", reason);
							ShowDetail(*target, true, reason, source);
							return;
						}
					}
				}
				structures.push_back(u);
			}
			if (replace) {
				if (structures.empty()) return;
				ClearProduction(Producers(), true);   // REQ UI-218
			}
			const bool shift = U::Keys().shift;   // 10-082: Shift queues the upgrade; a plain click on a flagged def clears first
			const unsigned char opts = static_cast<unsigned char>(option | (shift ? U::SHIFT : U::NONE));
			if (it.def != nullptr) U::Give(L, structures, UPGRADE_ORDER, {static_cast<float>(it.def->id)}, opts);
			else U::Give(L, structures, UPGRADE_ORDER, {}, opts);
			dirty = true;
			return;
		}
	}
}

void HudBuild::ClickOption(const Item& it, int button, int forced) {
	if (!it.why.empty() && button != 1) {         // unavailable (bld_reasons.lua): the one reason
		LOG("[HUD] %s", it.why.c_str());
		ShowDetail(*it.def, true, it.why);
		return;
	}
	const auto mods = U::Keys();
	const auto sel = M::Selection();
	const int id = -it.def->id;
	// A selected factory does not turn a builder's structure into a queue order.
	// Only producers offering this item may have their queues edited; Alt clears every selected one.
	const auto unavailable = [&](int u) {
		for (const auto& b: U::Buttons(u)) if (b.id == id) return button != 1 && b.disabled;
		return true;
	};
	const auto targets = B::OptionTargets(Producers(), button != 1 && mods.alt && forced == 0, [&](int u) { return !unavailable(u); });
	const auto& producers = targets.order;
	if (button == 1) {                            // only the editable queue may lose a run
		if (!B::SingleQueue(sel.size())) return;
		Cue("click");   // PARITY: UI_MFD_Click for a cancel too; the right button sends no click event, so the document cue misses it
		const int n = forced > 0 ? forced : B::Decrease(mods.ctrl, mods.shift, B::StepOf(M::ModOption("hud_queue_step")));
		for (const int f: producers) {
			const auto runs = Runs(f);
			RemoveRun(f, runs, B::LastRun(runs, it.def->id), n);
		}
	} else if ((it.def->Structure() || it.def->Placed()) && producers.empty()) {
		// A command refresh can move the item between press and release.
		for (const auto& b: U::ActiveButtons(true)) {
			if (b.id != id || b.disabled) continue;
			ClearProduction(targets.reset, true);
			U::Arm(b.index);
			if (deck == Deck::Builder && !mods.shift) group = -1;   // the map is free to place on
			break;
		}
	} else {
		const int n = forced > 0 ? forced : B::Decrease(mods.ctrl, mods.shift, B::StepOf(M::ModOption("hud_queue_step")));
		auto recipients = producers.empty() ? sel : producers;
		if (producers.empty()) std::erase_if(recipients, unavailable);
		if (recipients.empty()) return;
		ClearProduction(targets.reset, true);   // REQ UI-218: replace
		U::QueueProducts(L, recipients, std::vector<int>(n, -id));
	}
	dirty = true;
}

// UI-253, UI-254: validate the complete sequence before issuing any command.
// A nonempty result is the installed upgrade that still needs confirmation.
std::string HudBuild::Install(int unit, const std::string& name, bool shift, bool toggle, const std::string& confirmed) {
	const auto& set = SetOf(unit);
	const auto* u = set.Find(name);
	if (u == nullptr) return {};
	const auto buttons = U::Buttons(unit);
	if (!set.Locked(name, Installed(unit, u->slot)).empty()) return {};   // the rule refuses it too (Abilities::AllowUpgrade)
	if (!set.Offered(name, InstallNames(buttons))) return {};
	const bool active = M::Float(U::Param(L, unit, "cmd_upgrading"), 0.0f) == 1.0f;
	const auto plan = B::PlanUpgrade(set, *u, Installed(unit, u->slot), Queued(unit), shift || active, toggle);
	if (!plan.Authorized(confirmed)) return plan.confirm; // the slot may have changed while the question was open
	std::vector<int> commands;
	if (plan.remove) {
		const auto gone = std::find_if(buttons.begin(), buttons.end(),
			[&](const U::Button& b) { return b.name == "Remove " + u->slot && B::SlotRemoval(b.id); });
		if (gone == buttons.end() || gone->disabled) return {};
		commands.push_back(gone->id);
	}
	for (const auto& step: plan.steps) {
		const auto found = std::find_if(buttons.begin(), buttons.end(),
			[&](const U::Button& b) { return b.name == step && B::SlotInstall(b.id) && !b.disabled; });
		if (found == buttons.end()) return {};
		commands.push_back(found->id);
	}
	bool append = plan.append;
	for (const int command: commands) {
		U::Give(L, {unit}, command, {}, append ? U::SHIFT : U::NONE);
		append = true;
	}
	return {};
}
void HudBuild::Upgrade(const std::string& name, bool fromCell) {
	const auto sel = M::Selection();
	if (!CanUpgrade(sel)) return;
	const auto* target = SetOf(sel.front()).Find(name);
	if (target == nullptr) return;
	// An installed tile is a removal only for a uniform selection. A group
	// order and the OrderUpgrade API must leave already satisfied units alone.
	const bool toggle = fromCell && std::all_of(sel.begin(), sel.end(), [&](int unit) {
		return Installed(unit, target->slot) == name;
	});
	Replacement ask{name, U::Keys().shift, {}};
	std::set<std::string> conflicts;
	for (const int unit: sel) {
		const auto held = Install(unit, name, ask.shift, toggle);
		if (held.empty()) continue;
		conflicts.insert(held);
		ask.held.emplace(unit, held);
	}
	if (!conflicts.empty()) {
		std::string list;
		for (const auto& held: conflicts) list += (list.empty() ? "" : ", ") + held;
		replacement = std::move(ask);
		Call("WG.hudNative.Confirm", {"Replace " + list + " with " + name + "? This removes the installed upgrades.",
			std::string(NAME), std::string("replace"), name});
	}
	dirty = true;
}
void HudBuild::Replace(const std::string& name) {
	if (replacement.name != name) return;
	for (const auto& [unit, held]: replacement.held)
		if (U::Valid(unit)) Install(unit, name, replacement.shift, false, held);
	replacement = {};
	dirty = true;
}

bool HudBuild::All(const std::vector<int>& units, bool (HudBuild::*test)(int) const) const {
	return !units.empty() && std::all_of(units.begin(), units.end(), [&](int u) { return (this->*test)(u); });
}
bool HudBuild::Paused(int unit) const {
	const auto* def = U::Of(L, unit);
	// A factory's ordinary orders are its rally orders, independent of production.
	const auto orders = def != nullptr && def->factory ? U::FactoryOrders(L, unit, 1) : U::Orders(L, unit, 1);
	return !orders.empty() && orders.front().id == U::CMD_WAIT_ID;
}
std::vector<int> HudBuild::PausableUnits() const {
	auto units = M::Selection();
	std::erase_if(units, [&](int unit) {
		const auto* def = U::Of(L, unit);
		return def == nullptr || !B::Pausable(*def);
	});
	return units;
}
void HudBuild::ToggleRepeat() {                   // only when every selected unit is a factory; from mixed: all on (RE UI-232)
	const auto producers = Producers();
	if (producers.empty() || producers.size() != M::Selection().size()) return;
	U::Give(L, producers, U::CMD_REPEAT_ID, {All(producers, &HudBuild::RepeatOn) ? 0.0f : 1.0f});
	dirty = true;
}
void HudBuild::TogglePause(B::PauseMode mode) {
	if (drag) return;
	auto units = M::Selection();
	std::erase_if(units, [&](int unit) {
		const auto* def = U::Of(L, unit);
		return def == nullptr || !B::PauseKeyHolds(*def);
	});
	const auto list = B::PauseChanges(units, mode, [this](int u) { return Paused(u); });
	if (list.empty()) return;
	U::Give(L, list, U::CMD_WAIT_ID);
	dirty = true;
}
void HudBuild::SelectionChanged() {
	if (drag) DragEnd();
	dirty = true;
	auto chosen = M::Selection();
	std::sort(chosen.begin(), chosen.end());
	if (!Core::Input::KeepArmed(keysFor, chosen)) keys = Keys::Off;
	keysFor = std::move(chosen);
	answers.clear();                              // a key may have been bound since
	asked.clear();
	if (!ProfileIs("repeatselect", true)) return;   // OPT-REPEATSELECT: each factory once
	std::vector<int> list;
	for (const int u: M::Selection()) {
		const auto* def = U::Of(L, u);
		if (def != nullptr && def->factory && repeatSelect.Starts(u, U::Rule(u, B::REPEAT_GIVEN).has_value(), M::Frame())) list.push_back(u);
	}
	U::Give(L, list, U::CMD_REPEAT_ID, {1.0f});
}

// arguments: a placement drag is held; a text field or a dialog has the keys
void HudBuild::Update(float dt) {
	// Match the skin's side margins and the cell pitch. Use the actual
	// available grid width so changing UI scale keeps the last cell clickable.
	if (auto* strip = HudKit::El("build-grid"); deck != Deck::Builder && strip && strip->GetClientWidth() > 0) {
		const int capacity = std::max(1, static_cast<int>(strip->GetClientWidth() / ((deck == Deck::Factory ? 46.0f : 52.0f) * HudKit::DpRatio())));
		if (capacity != barSize) { barSize = capacity; dirty = true; }
	}
	if (shown && !hidden) {
		if (auto* row = HudKit::El("build-queue")) {
			const float x = row->GetScrollLeft();
			for (const char* id: {"bq-prev", "bq-left"}) Class(id, "disabled", x < 1.0f);
			for (const char* id: {"bq-next", "bq-right"}) Class(id, "disabled", x + row->GetClientWidth() >= row->GetScrollWidth() - 1.0f);
		}
	}
	if (detail && (hidden || ProfileString("buildcard") == "off")) HideDetail();
	PortLeavesTest(dt);
	DragWatch();
	textOrModal = ArgBool(1) || ArgBool(2);       // DESIGN: argument places
	MarkKeys();
	if (ArgBool(0) != dragging) {                 // the bar takes no pointer while a line build is dragged across it
		dragging = ArgBool(0);
		Class("hud", "placing-drag", dragging);
	}
	// Alt over the bar with producers selected: the next click replaces the queue (UI-218)
	bool replace = false;
	if (U::Keys().alt && shown && !hidden && !Producers().empty()) {
		for (auto* e = HudKit::Hover(); e != nullptr && !replace; e = e->GetParentNode()) replace = e->GetId() == "build";
	}
	if (replace != altReplace) {
		altReplace = replace;
		Class("hud", "alt-replace", replace);
	}
	progress += dt;
	if (progress > QUEUE_EVERY) {
		progress = 0.0f;
		if (shown && !hidden) {
			if (!dirty && type != B::SELECTION) RefreshSupport();
			if (type != B::SELECTION || Bulkhead()) Queue();
			Controls();
		}
	}
	if (dirty) Rebuild();
}

KT1_REGISTER_SYSTEM(HudBuild, 8024, HudBuild)

} // namespace KT1
