/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the economy bar (code/LuaUI/Widgets/hud_economy.lua).

#include "Game/KT1/Core/HudEconomy/Panel.h"
#include "Game/KT1/Host/HudEconomyReads.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string_view>

namespace KT1 {
namespace {

namespace E = Core::HudEconomy;
constexpr char NAME[] = "HudEconomy";
constexpr float REFRESH = 1.0f / 10.0f;   // DESIGN: seconds, UI-SPEC 5.2 E6
constexpr char OWNER[] = "data-kt1-hud-economy";
constexpr char DOT[] = " \xC2\xB7 ";
constexpr float SLIDE_TIME = 0.32f;       // DESIGN (2026-12-11): seconds for the bar to slide fully in or out (UI-308)
constexpr float BAR_HEIGHT_DP = 68.0f;    // the bar's height in hud.rcss (#eco); the edge tab hangs below it

constexpr const char* WARNING_NAMES[] = {"clear", "caution", "alert", "full"};
constexpr const char* STATUS_NAMES[] = {"ok", "caution", "alert", "full"};
constexpr const char* RATE_NAMES[] = {"healthy", "caution", "alert"};

struct CardElements {
	Rml::Element* card;
	Rml::Element* store;
	Rml::Element* capacity;
	Rml::Element* fill;
	Rml::Element* rate;
	Rml::Element* income;
	Rml::Element* expense;
	Rml::Element* reclaim;
	Rml::Element* balanceIn;
	Rml::Element* balanceOut;
	Rml::Element* status;
	Rml::Element* eta;
	Rml::Element* word;
};

std::optional<CardElements> FindCard(Rml::Element& panel, const Rml::String& id) {
	auto* card = panel.GetElementById(id);
	if (card == nullptr) return std::nullopt;
	const auto part = [&](const char* suffix) { return card->GetElementById(id + suffix); };
	const CardElements row{card, part("-cur"), part("-max"), part("-fill"), part("-rate"),
		part("-inc"), part("-exp"), part("-recl"), part("-balin"), part("-balout"), part("-status"), part("-eta"), part("-word")};
	if (!row.store || !row.capacity || !row.fill || !row.rate || !row.income || !row.expense || !row.reclaim
		|| !row.balanceIn || !row.balanceOut || !row.status || !row.eta || !row.word)
		return std::nullopt;
	return row;
}

std::string Decimal(float value) {
	char buffer[64];   // capacity for the vendored Lua formatter's float output
	spring_lua_format(value, "%.1f", buffer);
	return buffer;
}

std::string ReclaimNumber(float value) {
	return std::abs(value) >= 100.0f ? E::PlainInt(value) : Decimal(value);   // DESIGN: economy-panel reclaim precision
}

std::string Flow(float value, const char* maxText, float maxValue) {
	if (maxText != nullptr && value >= maxValue) return maxText;
	return E::PlainInt(std::max(0.0f, value));
}

void Text(Rml::Element* element, const Rml::String& text) {
	if (element != nullptr && element->GetInnerRML() != text) element->SetInnerRML(text);
}

void Width(Rml::Element* element, float width) {
	if (element != nullptr) element->SetProperty("width", Decimal(width) + "%");
}

void Attribute(Rml::Element* element, const char* key, const Rml::String& text) {
	if (element != nullptr && element->GetAttribute<Rml::String>(key, {}) != text) element->SetAttribute(key, text);
}

template <size_t N>
void Role(Rml::Element* element, const char* prefix, const char* const (&names)[N], size_t current) {
	if (element == nullptr) return;
	for (size_t i = 0; i < N; ++i)
		element->SetClass(Rml::String(prefix) + names[i], i == current);
}

std::string ApplyRow(const CardElements& el, const E::Resource& raw, const E::Readout& row,
		bool material, bool efficiency, bool warningsOff, const char* forcedEta, const char* maxText, float maxValue,
		bool bothLimiting) {
	const std::string name = material ? "Material" : "Power";
	const std::string other = material ? "Power" : "Material";
	Text(el.store, E::PlainInt(row.store));
	Text(el.capacity, E::PlainInt(row.capacity));
	Width(el.fill, row.fill);
	Text(el.rate, efficiency ? E::PlainInt(100.0f * row.efficiency) + "%" : E::SignedNet(row.net));   // DESIGN: percent
	Role(el.rate, "r-", RATE_NAMES, static_cast<size_t>(row.rateRole));

	const auto spend = Flow(row.spend, maxText, maxValue);
	Text(el.income, "+" + Flow(row.income, maxText, maxValue));
	Text(el.expense, spend == "0" ? spend : "-" + spend);
	el.expense->SetClass("requested", row.requested);
	const auto reclaimFigures = E::ReclaimFigures(ReclaimNumber(raw.reclaim), ReclaimNumber(raw.reclaimed), raw.fullReclaimers > 0.0f);
	const std::string reclaim = "reclaim " + reclaimFigures;
	Text(el.reclaim, reclaim);
	Attribute(el.income, "tipdesc", name + " produced per second, reclaim not counted. Reclaim: " + reclaimFigures + ".");
	Width(el.balanceIn, row.balanceIn);
	Width(el.balanceOut, row.balanceOut);

	Role(el.status, "s-", STATUS_NAMES, static_cast<size_t>(row.status));
	el.status->SetClass("plain", warningsOff);
	const std::string etaText = forcedEta != nullptr ? forcedEta : (row.limiting ? "" : row.eta.value_or(""));
	Text(el.eta, etaText);
	el.eta->SetClass("hidden", forcedEta == nullptr && (row.limiting || !row.showEta || etaText == "full"));
	if (row.limiting) {
		const std::string work = "work at " + std::to_string(E::WorkPercent(*row.limiting)) + " %";
		Text(el.word, row.word + DOT + work);
		Attribute(el.card, "tip", name + " is limiting: " + work);
		const std::string description = bothLimiting
			? name + " and " + other + " stores are both empty. Only work that uses a short resource slows down; "
			  "work that uses both runs at the smaller of the two shares."
			: "The " + name + " store is empty, so its consumers share the income: they " + work + ". Only consumers of "
			  + name + " slow down; work that uses only " + other + " keeps full speed (a shield on Power keeps working "
			  "through a Material shortage).";
		Attribute(el.card, "tipdesc", description);
	} else {
		Text(el.word, row.word);
		el.card->RemoveAttribute("tip");
		el.card->RemoveAttribute("tipdesc");
	}
	return reclaim;
}

void PushReadout(lua_State* L, const E::Readout& row, const std::string& reclaim) {
	lua_createtable(L, 0, 15);
	const auto number = [&](const char* key, float value) { lua_pushnumber(L, value); lua_setfield(L, -2, key); };
	const auto str = [&](const char* key, const char* value) { lua_pushstring(L, value); lua_setfield(L, -2, key); };
	number("cur", row.store);
	number("max", row.capacity);
	number("net", row.net);
	number("spend", row.spend);
	number("income", row.income);
	number("eff", row.efficiency);
	number("recl", row.reclaim);
	lua_pushboolean(L, row.requested);
	lua_setfield(L, -2, "requested");
	if (row.limiting) number("limiting", *row.limiting);
	if (row.eta) str("eta", row.eta->c_str());
	str("warn", WARNING_NAMES[static_cast<size_t>(row.warning)]);
	str("role", RATE_NAMES[static_cast<size_t>(row.rateRole)]);
	str("status", STATUS_NAMES[static_cast<size_t>(row.status)]);
	str("word", row.word.c_str());
	str("reclText", reclaim.c_str());
}

struct Tip { const char* part; const char* title; const char* before; const char* after; };   // the resource's name between
constexpr Tip TIPS[] = {
	{"store", "Storage", "", " in store and the most the store holds."},
	{"rate", "Rate", "Income plus reclaim minus spending, per second. Click to show efficiency (income and reclaim as a share of spending) instead.", nullptr},
	{"inc", "Income", "", " produced per second, reclaim not counted."},
	{"bal", "Income against spending", "Green: ", " coming in, left of the mark. Red: going out, right of it. The longer side wins."},
	{"status", "Status", "OK, or the warning that matters: STALL (running out, with the time left), STALLING (the store is empty and work slows), WASTING (the store is full and income is lost), FULL.", nullptr},
	{"exp", "Spending", "", " spent per second on building, repair, upkeep and the like. Red while the store is empty: what the work asks for."},
	{"recl", "Reclaim", "", " gained per second by reclaiming, and the total so far."},
};
constexpr std::array<const char*, 2> KEYS{"r1", "r2"};

class HudEconomy final: public HudKit::Panel {
public:
	HudEconomy(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_economy.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-90, {   // DESIGN: the widget's layer
			{"api", "hudEconomy.State", "state"},
			{"api", "hudEconomy.ToggleRateMode", "toggle"},
			{"api", "hudEconomy.RateMode", "ratemode"},
			{"take", "economy"},
			{"action", "ecopanel", "collapse"},   // UI-308: the bar hides and shows from a key as well as its tab
		}};
	}
	void Attach() override {
		for (size_t i = 0; i < KEYS.size(); ++i) {
			const std::string id = std::string("eco-") + KEYS[i], name = i == 0 ? "Material" : "Power";
			HudKit::Text(id + "-name", name);
			OnClick(id + "-rate", [this, key = std::string(KEYS[i])] { Call("WG.hudEconomy.ToggleRateMode", {key}); });
			for (const auto& t: TIPS) {
				auto* e = HudKit::El(id + "-" + t.part);
				if (e == nullptr) continue;
				e->SetAttribute("tip", std::string(t.title));
				e->SetAttribute("tipdesc", t.after == nullptr ? std::string(t.before) : t.before + name + t.after);
			}
		}
		OnClick("eco-tab", [this] { open = !open; });
	}
	void Taken() override {
		since = REFRESH;
		for (auto& row: rows) row.warning = E::Level::Clear;
		if (auto* panel = HudKit::El("eco")) panel->SetAttribute(OWNER, true);
	}
	void Released() override {
		hudStores.reset();
		if (auto* panel = HudKit::El("eco")) panel->RemoveAttribute(OWNER);
	}
	// arguments (none: the profile's modes and the "limit" event's): r1 and r2 show efficiency; the forced ETA texts or nil; the display limit's text or nil
	void Update(float dt) override {
		for (size_t i = 0; i < KEYS.size(); ++i) {
			const bool eff = ArgNil(0) ? Efficiency(KEYS[i]) : ArgBool(static_cast<int>(i));
			if (eff != efficiency[i]) since = REFRESH;
			efficiency[i] = eff;
			if (!ArgNil(0)) forced[i].reset();
			if (!ArgNil(2 + static_cast<int>(i))) forced[i] = ArgString(2 + static_cast<int>(i));   // DESIGN: argument places
		}
		Slide(dt);
		since += dt;
		if (since >= REFRESH) Refresh();
	}
	int Event(const std::string& name) override {   // "state", key -> the row's figures
		if (name == "collapse") open = !open;
		if (name == "limit") limit = ArgNil(0) ? std::optional<std::string>() : ArgString(0);
		else if (name == "toggle" || name == "ratemode") {
			const auto key = ArgString(0);
			if (name == "ratemode") {
				lua_pushstring(L, Efficiency(key.c_str()) ? "eff" : "net");
				return 1;
			}
			SetProfileField("ratemode", key.c_str(), std::string(Efficiency(key.c_str()) ? "net" : "eff"));
			Call("WG.hud.SaveProfile");
			since = REFRESH;
		}
		if (name != "state") return 0;
		const size_t i = ArgString(0) == KEYS[1] ? 1 : 0;
		PushReadout(L, rows[i], reclaim[i]);
		return 1;
	}

private:
	// UI-308 / UI-504: the bar slides in at the start and off the top and back from its edge tab; with the interface
	// animations option off it shows and hides at once. Income and spending stay hidden while it moves.
	void Slide(float dt) {
		const float target = open ? 1.0f : 0.0f;
		if (ProfileIs("uianim", false) || dt <= 0.0f) shown = target;
		else shown = target > shown ? std::min(target, shown + dt / SLIDE_TIME) : std::max(target, shown - dt / SLIDE_TIME);
		auto* panel = HudKit::El("eco");
		if (panel == nullptr) return;
		if (shown != drawn) {
			drawn = shown;
			panel->SetProperty("top", Decimal(-BAR_HEIGHT_DP * (1.0f - shown)) + "dp");
		}
		panel->SetClass("sliding", shown < 1.0f);
		if (auto* tab = HudKit::El("eco-tab")) {
			tab->SetClass("open", open);
			const char* desc = open ? "Hide the economy bar." : "Show the economy bar.";
			if (tab->GetAttribute<Rml::String>("tipdesc", {}) != desc) tab->SetAttribute("tipdesc", Rml::String(desc));
		}
	}
	bool Efficiency(const char* key) const {
		const auto mode = ProfileField("ratemode", key);
		const auto* text = std::get_if<std::string>(&mode);
		return text != nullptr && *text == "eff";
	}
	void Refresh() {
		since = 0.0f;
		auto* panel = HudKit::El("eco");
		const auto viewed = ReadViewedHudEconomy(L);
		if (panel == nullptr || !viewed) return;
		for (size_t i = 0; i < KEYS.size(); ++i) rows[i] = E::Read(viewed->resources[i], i == 0, rows[i].warning);
		const bool both = rows[0].limiting.has_value() && rows[1].limiting.has_value();
		panel->SetClass("viewhidden", viewed->hidden);
		if (!ArgNil(0)) limit = ArgNil(4) ? std::optional<std::string>() : ArgString(4);   // DESIGN: argument place
		hudStores.emplace();
		for (size_t i = 0; i < KEYS.size(); ++i) (*hudStores)[i] = {rows[i].store, rows[i].capacity, rows[i].spend, rows[i].net};
		for (size_t i = 0; i < KEYS.size(); ++i) {
			const auto card = FindCard(*panel, std::string("eco-") + KEYS[i]);
			if (!card) continue;
			reclaim[i] = ApplyRow(*card, viewed->resources[i], rows[i], i == 0, efficiency[i], ProfileIs("ecowarn", false),
				forced[i] ? forced[i]->c_str() : nullptr, limit ? limit->c_str() : nullptr, limit ? std::strtof(limit->c_str(), nullptr) : 0.0f, both);
		}
	}

	std::array<E::Readout, 2> rows{};
	std::array<std::string, 2> reclaim;
	std::array<std::optional<std::string>, 2> forced;   // DESIGN: argument places
	std::optional<std::string> limit;           // the display limit's text (UI-GAP-021 R2)
	std::array<bool, 2> efficiency{};
	float since = REFRESH;
	bool open = true;                           // the player's choice: the bar on screen
	float shown = 0.0f;                         // how much of the bar is on screen, 0..1; 0 at the start so it slides in
	float drawn = -1.0f;                        // the last value applied to the document
};

} // namespace

KT1_REGISTER_SYSTEM(HudEconomy, 8001, HudEconomy)

} // namespace KT1
