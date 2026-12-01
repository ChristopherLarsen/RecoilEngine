/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: viewed-army economy presentation. The Lua panel still supplies profile choices and its refresh cadence.

#include "Game/KT1/Core/HudEconomy/Archive.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"
#include "Game/KT1/Host/HudEconomyReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "Rml/SolLua/plugin/SolLuaDocument.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core.h>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>

namespace KT1 {
namespace {

namespace E = Core::HudEconomy;
constexpr char NAME[] = "HudEconomy";
constexpr char OWNER[] = "data-kt1-hud-economy";
constexpr char OWNED_TIP[] = "data-kt1-hud-economy-tip";
constexpr char DOT[] = " \xC2\xB7 ";

constexpr const char* WARNING_NAMES[] = {"clear", "caution", "alert", "full"};
constexpr const char* STATUS_NAMES[] = {"ok", "caution", "alert", "full"};
constexpr const char* RATE_NAMES[] = {"healthy", "caution", "alert"};

Rml::Element* GetPanel(lua_State* L, int documentArg) {
	if (CLuaHandle::GetHandleSynced(L)) return nullptr;
	auto* ui = RmlGui::GetLuaState();
	if (ui == nullptr || CLuaHandle::GetHandle(L) != CLuaHandle::GetHandle(ui)) return nullptr;
	const auto* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return nullptr;
	if (lua_isnoneornil(L, documentArg)) {
		// The earlier optional widget only called the tracked native document route.
		auto* document = !Registry::Get().RequiresHudEconomy() ? OwnedHudDocument() : nullptr;
		return document == nullptr ? nullptr : document->GetElementById("eco");
	}
	auto* context = RmlGui::GetContext("hud");
	auto* document = context == nullptr ? nullptr : context->GetDocument("hud");
	if (document == nullptr) return nullptr;
	const sol::object supplied(L, documentArg);
	using LuaDocument = Rml::SolLua::SolLuaDocument;
	// Compare to the live context object before ever dereferencing the Lua handle.
	if (!supplied.is<LuaDocument*>() || supplied.as<LuaDocument*>() != document) return nullptr;
	return document->GetElementById("eco");
}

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

E::Level PreviousWarning(lua_State* L, int index) {
	const char* value = lua_tostring(L, index);
	if (value == nullptr) return E::Level::Clear;
	const std::string_view text(value);
	if (text == "caution") return E::Level::Caution;
	if (text == "alert") return E::Level::Alert;
	return E::Level::Clear;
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
	Text(el.rate, efficiency ? E::PlainInt(100.0f * row.efficiency) + "%" : E::SignedNet(row.net));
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
		const std::string title = name + " is limiting: " + work;
		Attribute(el.card, "tip", title);
		const std::string description = bothLimiting
			? name + " and " + other + " stores are both empty. Only work that uses a short resource slows down; "
			  "work that uses both runs at the smaller of the two shares."
			: "The " + name + " store is empty, so its consumers share the income: they " + work + ". Only consumers of "
			  + name + " slow down; work that uses only " + other + " keeps full speed (a shield on Power keeps working "
			  "through a Material shortage).";
		Attribute(el.card, "tipdesc", description);
		Attribute(el.card, OWNED_TIP, title + "\n" + description);
	} else {
		Text(el.word, row.word);
		if (el.card->HasAttribute(OWNED_TIP)) {
			const auto ownTip = el.card->GetAttribute<Rml::String>(OWNED_TIP, {});
			const auto title = el.card->GetAttribute<Rml::String>("tip", {});
			const auto description = el.card->GetAttribute<Rml::String>("tipdesc", {});
			const auto separator = ownTip.find('\n');
			if (separator != Rml::String::npos) {
				if (title == ownTip.substr(0, separator)) el.card->RemoveAttribute("tip");
				if (description == ownTip.substr(separator + 1)) el.card->RemoveAttribute("tipdesc");
			}
			el.card->RemoveAttribute(OWNED_TIP);
		}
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

int LDocumentReady(lua_State* L) {
	auto* panel = GetPanel(L, 1);
	lua_pushboolean(L, panel != nullptr && FindCard(*panel, "eco-r1") && FindCard(*panel, "eco-r2"));
	return 1;
}

int LRefresh(lua_State* L) {
	auto* panel = GetPanel(L, 9);
	if (panel == nullptr) return 0;
	const auto material = FindCard(*panel, "eco-r1");
	const auto power = FindCard(*panel, "eco-r2");
	if (!material || !power) return 0;
	const CardElements* cards[] = {&*material, &*power};
	const auto viewed = ReadViewedHudEconomy(L);

	const bool warningsOff = lua_toboolean(L, 1);
	const char* maxText = lua_isnoneornil(L, 2) ? nullptr : lua_tostring(L, 2);
	const float maxValue = lua_tonumber(L, 2);
	const bool efficiency[] = {lua_toboolean(L, 3) != 0, lua_toboolean(L, 4) != 0};
	const E::Readout rows[] = {
		E::Read(viewed.resources[0], true, PreviousWarning(L, 5)),
		E::Read(viewed.resources[1], false, PreviousWarning(L, 6)),
	};
	const bool both = rows[0].limiting.has_value() && rows[1].limiting.has_value();
	panel->SetClass("viewhidden", viewed.hidden);
	for (size_t i = 0; i < std::size(rows); ++i) {
		const int etaArg = 7 + int(i);
		const char* forcedEta = lua_type(L, etaArg) == LUA_TSTRING ? lua_tostring(L, etaArg) : nullptr;
		const auto reclaim = ApplyRow(*cards[i], viewed.resources[i], rows[i],
			i == 0, efficiency[i], warningsOff, forcedEta, maxText, maxValue, both);
		PushReadout(L, rows[i], reclaim);
	}
	if (!panel->HasAttribute(OWNER)) panel->SetAttribute(OWNER, true);
	return 2;
}

int LRequiredArchiveVersion(lua_State* L) {
	if (!Registry::Get().RequiresHudEconomy()) return 0;
	lua_pushinteger(L, E::ARCHIVE_VERSION);
	return 1;
}

class HudEconomy : public Rule {
public:
	HudEconomy() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_economy.lua (viewed-army resource presentation)", false};
		info.persist = Core::Registry::Persist::Stateless;
		return info;
	}
	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Refresh", LRefresh);
		LuaPushNamedCFunc(L, "DocumentReady", LDocumentReady);
		LuaPushNamedCFunc(L, "RequiredArchiveVersion", LRequiredArchiveVersion);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudEconomy, 8001, HudEconomy)

} // namespace KT1
