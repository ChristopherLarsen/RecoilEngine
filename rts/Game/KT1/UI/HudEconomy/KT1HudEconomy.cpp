/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the economy bar (code/LuaUI/Widgets/hud_economy.lua).

#include "Game/KT1/Core/HudEconomy/Levels.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"
#include "Game/KT1/Core/HudHost/HudLook.h"
#include "Game/KT1/Core/HudKit/Beat.h"
#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Host/HudBeat.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudEconomyReads.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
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
constexpr float AT_ONCE = 3600.0f;         // DESIGN: seconds, more than any wait: the next update refreshes
constexpr char OWNER[] = "data-kt1-hud-economy";
constexpr char DOT[] = " \xC2\xB7 ";
constexpr float BOX_REFRESH = 0.5f;       // DESIGN: seconds, the box reads every own unit
constexpr float SLIDE_TIME = 0.32f;       // DESIGN (2026-12-11): seconds for the bar to slide fully in or out (UI-308)

constexpr const char* WARNING_NAMES[] = {"clear", "caution", "alert", "full"};
constexpr const char* STATUS_NAMES[] = {"ok", "caution", "alert", "full"};
constexpr const char* RATE_NAMES[] = {"healthy", "caution", "alert"};

struct CardElements {
	Rml::Element* card;
	Rml::Element* store;
	Rml::Element* capacity;
	Rml::Element* fill;
	Rml::Element* rate;
	Rml::Element* unit;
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
	const CardElements row{card, part("-cur"), part("-max"), part("-fill"), part("-rate"), part("-unit"),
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

// The card's face as the original's economy.lua: whole numbers, no abbreviation or separators, fmtnum's clamp
// (0..99999999). The inspector keeps exact values with thousands separators.
constexpr float FACE_MAX = 99999999.0f;   // PARITY: economy.lua fmtnum
std::string Amount(float value, bool compact = true) {
	if (compact) return E::PlainInt(std::clamp(value, 0.0f, FACE_MAX));
	if (value < 0.0f) return "-" + Amount(-value, compact);
	auto digits = E::PlainInt(value);
	for (size_t i = digits.size(); i > 3; i -= 3) digits.insert(i - 3, ",");
	return digits;
}

std::string Net(float value, bool compact = true) {
	if (compact) {   // PARITY: economy.lua string.format("%+d", income - expense): "+0" at zero
		const std::string n = E::PlainInt(std::clamp(value, -FACE_MAX, FACE_MAX));
		return n[0] == '-' ? n : "+" + n;
	}
	if (std::abs(value) < 1000.0f) return E::SignedNet(value);
	return (value > 0.0f ? "+" : "") + Amount(value, compact);
}

// Bulkhead: a sign on every change, zero too, and thousands separated
std::string Signed(float value) {
	const std::string digits = Amount(std::min(std::abs(value), FACE_MAX), false);
	return (value < 0.0f && digits != "0" ? "\xE2\x88\x92" : "+") + digits;
}
std::string Spent(float value) { return "\xE2\x88\x92" + Amount(std::clamp(value, 0.0f, FACE_MAX), false); }

std::string Flow(float value, const char* maxText, float maxValue) {
	if (maxText != nullptr && value >= maxValue) return maxText;
	return Amount(std::max(0.0f, value));
}

void Text(Rml::Element* element, const Rml::String& text) {
	if (element != nullptr && element->GetInnerRML() != text) element->SetInnerRML(text);
}

void Width(Rml::Element* element, float width) {
	if (element != nullptr) HudKit::Style(*element, "width", Decimal(width) + "%");
}


template <size_t N>
void Role(Rml::Element* element, const char* prefix, const char* const (&names)[N], size_t current) {
	if (element == nullptr) return;
	for (size_t i = 0; i < N; ++i)
		element->SetClass(Rml::String(prefix) + names[i], i == current);
}

std::string ApplyRow(const CardElements& el, const E::Resource& raw, const E::Readout& row,
		bool bulkhead, bool efficiency, bool warningsOff, const char* flash, const char* forcedEta, const char* maxText, float maxValue) {
	bool dense = std::max({row.store, row.capacity, row.spend, row.income, row.reclaim, std::abs(row.net)}) >= 10000.0f;
	if (bulkhead) {                          // the top line's place is fixed: smaller figures when it holds more than this
		constexpr size_t FITS = 23;          // DESIGN: characters, as in 885,600 / 1,152,000 +10,350
		dense = Amount(row.store, false).size() + Amount(row.capacity, false).size() + Amount(std::abs(row.net), false).size() + 1 > FITS;
	}
	el.card->SetClass("dense", dense);
	if (bulkhead) {
		Text(el.store, Amount(std::clamp(row.store, 0.0f, FACE_MAX), false));
		Text(el.capacity, Amount(std::clamp(row.capacity, 0.0f, FACE_MAX), false));
	} else {
		Text(el.store, Amount(row.store));
		Text(el.capacity, Amount(row.capacity));
	}
	Text(el.rate, efficiency ? E::PlainInt(100.0f * row.efficiency) + "%" : bulkhead ? Signed(row.net) : Net(row.net));   // DESIGN: percent
	Text(el.unit, efficiency ? "eff." : "/s");
	Role(el.rate, "r-", RATE_NAMES, static_cast<size_t>(E::ShownRole(row)));
	if (flash != nullptr) HudKit::Style(*el.rate, "color", flash);
	else el.rate->RemoveProperty("color");
	const auto spend = Flow(row.spend, maxText, maxValue);
	const bool capped = maxText != nullptr && std::max(row.income, row.spend) >= maxValue;
	if (bulkhead && !capped) {
		Text(el.income, Signed(row.income));
		Text(el.expense, Spent(row.spend));
		HudKit::Class(el.card->GetId() + "-rec", "hidden", E::PlainInt(raw.reclaim) == "0");
	} else {
		Text(el.income, "+" + Flow(row.income, maxText, maxValue));
		Text(el.expense, std::string(row.requested ? "REQ " : "") + "-" + spend);   // PARITY: economy.lua "-%d", "-0" too
	}
	el.expense->SetClass("requested", row.requested);
	Text(el.reclaim, "+" + Amount(raw.reclaim));   // PARITY: economy.lua '+' .. fmtnum(reclaimRate)
	Width(el.fill, row.fill);
	Width(el.balanceIn, row.balanceIn);
	Width(el.balanceOut, row.balanceOut);
	Role(el.status, "s-", STATUS_NAMES, static_cast<size_t>(row.status));
	el.status->SetClass("plain", warningsOff);
	auto word = row.word;
	auto eta = forcedEta != nullptr ? std::string(forcedEta) : row.eta.value_or("");
	if (!forcedEta && (!row.showEta || eta == "full")) eta.clear();
	// Keep the warning and work share together. The inspector spells out the cause.
	if (row.limiting) word = "Stall " + std::to_string(E::WorkPercent(*row.limiting)) + "%";
	else if (word.starts_with("WASTING ")) word = "Wasting";  // rate is alongside
	else if (!eta.empty()) {
		if (word == "OK") word.clear();
		if (word == "STALL" && eta.starts_with("empty in ")) eta.erase(0, 6);
	}
	Text(el.word, word);
	Text(el.eta, eta);
	el.eta->SetClass("hidden", eta.empty());
	return "reclaim " + E::ReclaimFigures(ReclaimNumber(raw.reclaim), ReclaimNumber(raw.reclaimed), raw.fullReclaimers > 0.0f);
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

struct Field { const char* id; const char* title; };
constexpr Field FIELDS[] = {{"status", "Status"}, {"store", "Storage"}, {"gauge", "Storage"}, {"net", "Rate"},
	{"inc", "Income"}, {"rec", "Reclaim"}, {"bal", "Balance"}, {"exp", "Spending"}};
struct Focus {
	size_t resource, field;
	bool operator==(const Focus&) const = default;
};

std::string Inspector(const Focus& focus, const E::Resource& raw, const E::Readout& row, const E::Readout& other, bool efficiency) {
	const auto& field = FIELDS[focus.field];
	const std::string_view key(field.id);
	std::string result = std::string("<div class=\"eco-detail-title ") + (focus.resource ? "power\">Power" : "material\">Material") + DOT + field.title + "</div>";
	const auto line = [&](const char* label, const std::string& value) {
		result += std::string("<div class=\"eco-detail-line\"><span>") + value + "</span>" + label + "</div>";
	};
	const auto rate = [](float n) { return Amount(n, false) + "/s"; };
	std::string note;
	if (key == "store" || key == "gauge" || key == "status") {
		line("Stored", Amount(row.store, false));
		line("Capacity", Amount(row.capacity, false));
		if (key != "status") line("Fill", E::PlainInt(row.fill) + "%");
		line("Net", Net(row.net, false) + "/s");
		if (row.limiting) {
			line("Work share", std::to_string(E::WorkPercent(*row.limiting)) + "%");
			if (other.limiting) line("Combined share", std::to_string(E::WorkPercent(std::min(*row.limiting, *other.limiting))) + "%");
			note = "Only work using a depleted resource slows down.";
		} else note = row.word + (row.eta && row.showEta ? DOT + *row.eta : "");
	} else if (key == "exp") {
		const float request = raw.request.value_or(0.0f), grant = raw.granted.value_or(0.0f);
		line("Requested", rate(request));
		line("Granted", rate(grant));
		line("Shortfall", rate(std::max(0.0f, request - grant)));
		note = row.requested ? "REQ shows demand before rationing." : "Includes construction, repairs and upkeep.";
	} else {
		if (key != "rec") line("Production", rate(row.income));
		line("Reclaim", ReclaimNumber(row.reclaim) + "/s");
		if (key != "rec") line("Gross", rate(row.income + row.reclaim));
		if (key == "inc" || key == "rec") {
			line("Total reclaimed", ReclaimNumber(raw.reclaimed));
			note = raw.fullReclaimers > 0.0f ? "Storage full. Reclaimers are waiting." : "Production excludes reclaim.";
		} else {
			line(row.requested ? "Requested" : "Spending", rate(row.spend));
			line("Net", Net(row.net, false) + "/s");
			line("Efficiency", E::PlainInt(100.0f * row.efficiency) + "%");
			note = key == "bal" ? "Income extends left. Spending extends right." :
				(efficiency ? "Click to show net income." : "Click to show efficiency.");
		}
	}
	return result + "<div class=\"eco-detail-note\">" + note + "</div>";
}
constexpr std::array<const char*, 2> KEYS{"r1", "r2"};

// Bulkhead's box over a resource: where its income and spending come from. Without the units' figures: the two totals
std::string SourcesBox(size_t resource, const E::Resource& raw, const E::Readout& row, const std::optional<E::Sources>& from) {
	const bool material = resource == 0;
	std::string out = std::string("<div class=\"eco-detail-title ") + (material ? "material" : "power") + "\">"
		+ HudData::T(material ? "hud.eco.material_each" : "hud.eco.power_each") + "</div>";
	const auto line = [&](const std::string& label, const std::string& value) {
		out += "<div class=\"eco-detail-line\"><span>" + value + "</span>" + label + "</div>";
	};
	if (!from) {
		line(HudData::T("hud.eco.income"), Signed(row.income));
		if (E::PlainInt(row.reclaim) != "0") line(HudData::T("hud.eco.reclaim"), Signed(row.reclaim));
		line(HudData::T("hud.eco.spending"), Spent(row.spend));
		return out;
	}
	for (const auto& one: E::Lines(*from, material, raw)) {
		std::string label = HudData::T(std::string("hud.eco.") + one.text);
		if (std::string_view(one.text) == "converters")
			label = HudData::T(from->convertersOff > 0 ? "hud.eco.converters_off" : "hud.eco.converters",
				{{"n", std::to_string(from->convertersOn)}, {"off", std::to_string(from->convertersOff)}});
		line(label, one.amount > 0.0f || (material && one.amount == 0.0f && std::string_view(one.text) == "converters") ? Signed(one.amount) : Spent(-one.amount));
	}
	if (!material && from->convertersOff > 0)
		out += "<div class=\"eco-detail-note\">" + HudData::T("hud.eco.converters_need", {{"n", Amount(from->convertersNeed, false)}}) + "</div>";
	return out;
}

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
			{"callin", "KeyPress", "key"},
			{"action", "ecopanel", "collapse"},   // UI-308: the bar hides and shows from a key as well as its tab
		}};
	}
	void Attach() override {
		for (size_t i = 0; i < KEYS.size(); ++i) {
			const std::string id = std::string("eco-") + KEYS[i], name = i == 0 ? "Material" : "Power";
			HudKit::Text(id + "-name", name);
			if (Bulkhead()) {                 // the whole row opens its box, and only the rate can be clicked
				const Focus focus{i, 0};
				On(id, "mouseover", [this, focus](const Rml::Dictionary&) { hover = focus; since = AT_ONCE; });
				On(id, "mouseout", [this, focus](const Rml::Dictionary&) {
					if (hover == focus) hover.reset();
					since = AT_ONCE;
				});
				OnClick(id + "-net", [this, i] {
					Call("WG.hudEconomy.ToggleRateMode", {std::string(KEYS[i])});
					Call("WG.sound.UI", {std::string("click")});
					since = AT_ONCE;
				});
				continue;
			}
			for (size_t j = 0; j < std::size(FIELDS); ++j) {
				auto target = id + "-" + FIELDS[j].id;
				const bool toggle = std::string_view(FIELDS[j].id) == "net";
				if (toggle && !HudKit::El(target)) target = id + "-rate";
				if (!HudKit::El(target)) continue;
				const Focus focus{i, j};
				On(target, "mouseover", [this, focus](const Rml::Dictionary&) { hover = focus; since = AT_ONCE; });
				On(target, "mouseout", [this, focus](const Rml::Dictionary&) {
					if (hover == focus) hover.reset();
					since = AT_ONCE;
				});
				OnClick(target, [this, toggle, focus] {
					if (toggle) Call("WG.hudEconomy.ToggleRateMode", {std::string(KEYS[focus.resource])});
					else if (pinned == focus) pinned.reset();
					else pinned = focus;
					Call("WG.sound.UI", {std::string("click")});
					since = AT_ONCE;
				});
			}
		}
		OnClick("eco-tab", [this] { open = !open; Call("WG.sound.UI", {std::string("click")}); });
	}
	void Taken() override {
		lastDetail.clear();
		hover.reset();
		pinned.reset();
		drawn = -1.0f;
		since = AT_ONCE;
		levels.Reset();
		sources.reset();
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
			if (eff != efficiency[i]) since = AT_ONCE;
			efficiency[i] = eff;
			if (!ArgNil(0)) forced[i].reset();
			if (!ArgNil(2 + static_cast<int>(i))) forced[i] = ArgString(2 + static_cast<int>(i));   // DESIGN: argument places
		}
		bulkhead = Bulkhead();
		if (bulkhead) {
			levels.Pass(dt);
			Flash();
		} else Slide(dt);
		since += dt;
		sourcesAge += dt;
		if (Due()) Refresh();
	}
	int Event(const std::string& name) override {   // "state", key -> the row's figures
		if (name == "key") {
			constexpr int ESCAPE = 27;   // DESIGN: dismiss a pinned readout
			if (!pinned || static_cast<int>(ArgNumber(0)) != ESCAPE) return 0;
			pinned.reset();
			hover.reset();
			since = AT_ONCE;
			lua_pushboolean(L, true);
			return 1;
		}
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
			since = AT_ONCE;
		}
		if (name != "state") return 0;
		const size_t i = ArgString(0) == KEYS[1] ? 1 : 0;
		PushReadout(L, rows[i], reclaim[i]);
		return 1;
	}

private:
	// KT1HudBeat: Bulkhead's figures change on every second beat. Classic keeps its rate: its blink counts the refreshes.
	bool Due() {
		const auto beat = HudKit::Beat();
		if (!beat || !bulkhead || classic) return since >= REFRESH;
		constexpr int EVERY = 2;             // DESIGN: beats, five times a second
		return figureBeat.Due(*beat, EVERY) || since >= AT_ONCE;
	}
	// UI-308 / UI-504: the bar slides in at the start and off the top and back from its edge tab; with the interface
	// animations option off it shows and hides at once. Income and spending stay hidden while it moves.
	void Slide(float dt) {
		const float target = open ? 1.0f : 0.0f;
		if (ProfileIs("uianim", false) || dt <= 0.0f) shown = target;
		else shown = target > shown ? std::min(target, shown + dt / SLIDE_TIME) : std::max(target, shown - dt / SLIDE_TIME);
		auto* panel = HudKit::El("eco");
		if (panel == nullptr) return;
		// Measure after text scaling. A relative slide keeps the expanded footprint in the left column.
		const float ratio = HudKit::DpRatio();
		const float height = panel->GetOffsetHeight();
		if (height > 0.0f && ratio > 0.0f) {
			const float top = -(height + 16.0f * ratio) * (1.0f - shown);
			if (top != drawn) {
				drawn = top;
				panel->SetProperty("top", Decimal(top) + "px");
			}
		}
		if (!open) { hover.reset(); pinned.reset(); }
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
		if (bulkhead) return Plates(*panel, *viewed);
		const auto focus = hover && !ProfileIs("tooltips", false) ? hover : pinned;
		const bool inspect = open && !viewed->hidden && focus && shown >= 1.0f;
		if (auto* detail = HudKit::El("eco-detail")) {
			detail->SetClass("hidden", !inspect);
			HudKit::Class("converter", "eco-covered", inspect);
			if (inspect) {
				const auto i = focus->resource;
				auto content = Inspector(*focus, viewed->resources[i], rows[i], rows[1 - i], efficiency[i]);
				if (content != lastDetail) detail->SetInnerRML(lastDetail = std::move(content));
			}
		}
		panel->SetClass("viewhidden", viewed->hidden);
		Figures(*panel, *viewed);
	}

	void Figures(Rml::Element& panel, const ViewedHudEconomy& viewed) {
		if (!ArgNil(0)) limit = ArgNil(4) ? std::optional<std::string>() : ArgString(4);   // DESIGN: argument place
		hudStores.emplace();
		for (size_t i = 0; i < KEYS.size(); ++i) (*hudStores)[i] = {rows[i].store, rows[i].capacity, rows[i].spend, rows[i].net};
		for (size_t i = 0; i < KEYS.size(); ++i) {
			const auto card = FindCard(panel, std::string("eco-") + KEYS[i]);
			if (!card) continue;
			const bool warningsOff = ProfileIs("ecowarn", false);
			// the low Power flash, and the full Material store's (UI27)
			const char* blink = i == 0 ? fullFlash.Next(rows[i].storeFull && !warningsOff, rows[i].net < 0.0f)
				: lowFlash.Next(rows[i].lowFlash && !warningsOff);
			reclaim[i] = ApplyRow(*card, viewed.resources[i], rows[i], bulkhead, efficiency[i], warningsOff, bulkhead && !classic ? nullptr : blink,
				forced[i] ? forced[i]->c_str() : nullptr, limit ? limit->c_str() : nullptr, limit ? std::strtof(limit->c_str(), nullptr) : 0.0f);
		}
	}

	// Bulkhead: the figures (new or classic), the levels beside them and the box over a resource
	void Plates(Rml::Element& panel, const ViewedHudEconomy& viewed) {
		classic = Core::HudHost::ClassicResources(ProfileString(Core::HudHost::RESOURCES_KEY));
		const bool shows = open && !viewed.hidden;
		HudKit::Class("pan-eco", "classic", classic);
		HudKit::Class("eco", "hidden", !shows);
		HudKit::Class("bars", "hidden", !shows || classic);
		Figures(panel, viewed);
		const int speed = E::BuildSpeed(rows[0], rows[1]), deficit = E::Deficit(rows[1]);
		constexpr int ALL = 100;             // DESIGN: percent
		HudKit::Text("eco-speed", std::to_string(speed) + "%");
		HudKit::Class("eco-r1-lack", "bad", speed < ALL);
		HudKit::Text("eco-deficit", std::to_string(deficit) + "%");
		HudKit::Class("eco-r2-lack", "hidden", deficit == 0);

		if (viewed.team != team) {
			team = viewed.team;
			levels.Reset();
			sources.reset();
		}
		if (shows) levels.Read(rows[0], rows[1], !classic && !Truthy("reducemotion") && !ProfileIs("ecowarn", false));
		else levels.Reset();
		HudKit::Class("bars", "is-low", levels.Border() == E::Alarm::Low);
		HudKit::Class("bars", "is-over", levels.Border() == E::Alarm::Over);
		constexpr std::array<const char*, 2> FILLS{"lv-material", "lv-power"};
		for (size_t i = 0; i < FILLS.size(); ++i)
			if (auto* fill = HudKit::El(FILLS[i])) HudKit::Style(*fill, "height", Decimal(rows[i].fill) + "%");

		const bool inspect = shows && hover && !ProfileIs("tooltips", false);
		HudKit::Class("eco-detail", "hidden", !inspect);
		if (!inspect) {
			sources.reset();
			return;
		}
		if (!sources || sourcesAge >= BOX_REFRESH) {
			sources = ReadHudEconomySources(L);
			sourcesAge = 0.0f;
		}
		const auto i = hover->resource;
		HudKit::Text("eco-detail", SourcesBox(i, viewed.resources[i], rows[i], *sources));
	}
	void Flash() {
		auto* flash = HudKit::El("lv-flash");
		if (flash == nullptr) return;
		HudKit::Class("lv-flash", "over", levels.FlashColour() == E::Alarm::Over);
		HudKit::Style(*flash, "opacity", HudKit::Number(levels.Flash(), "%.3f"));
	}

	bool bulkhead = false, classic = false;
	Core::HudKit::OnBeat figureBeat;
	int team = -1;
	E::Levels levels;
	std::optional<std::optional<E::Sources>> sources;   // while the box is open; inside: nothing when the units may not be read
	float sourcesAge = 0.0f;
	std::array<E::Readout, 2> rows{};
	E::FullFlash fullFlash;                     // Material
	E::LowFlash lowFlash;                       // Power
	std::array<std::string, 2> reclaim;
	std::array<std::optional<std::string>, 2> forced;   // DESIGN: argument places
	std::optional<std::string> limit;           // the display limit's text (UI-GAP-021 R2)
	std::array<bool, 2> efficiency{};
	float since = AT_ONCE;
	bool open = true;                           // the player's choice: the bar on screen
	float shown = 0.0f;                         // how much of the bar is on screen, 0..1; 0 at the start so it slides in
	std::optional<Focus> hover, pinned;
	std::string lastDetail;
	float drawn = -1.0f;                        // the last value applied to the document
};

} // namespace

KT1_REGISTER_SYSTEM(HudEconomy, 8001, HudEconomy)

} // namespace KT1
