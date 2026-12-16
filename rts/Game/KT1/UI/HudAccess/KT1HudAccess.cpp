/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Accessibility settings: the team palette, text size, key labels and voice captions (code/LuaUI/Widgets/hud_access.lua). The
// widget hands over the match's own team colours, the voice lines and the options' changes.

#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Core/HudPanels/TeamColours.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <cstdlib>
#include <map>

namespace KT1 {
namespace {

constexpr char NAME[] = "HudAccess";
constexpr float CAPTION_S = 3.0f;         // PLACEHOLDER: seconds
constexpr float SHORTEST = 0.5f;          // DESIGN: seconds
constexpr float REFRESH = 0.1f;           // DESIGN: seconds
constexpr float BYTE = 255.0f;            // DESIGN: a colour channel
using Rgb = Core::HudPanels::TeamRgb;

class HudAccess final: public HudKit::Panel {
public:
	HudAccess(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_access.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-95, {   // DESIGN: the widget's layer
			{"lua", "access", ""},
			{"start", "", "apply"},
			{"on", "options", "apply"},
			{"step", "", "", {"hudAccess.Listen"}},
			{"shutdown", "", "shutdown"},
			{"api", "hudAccess.Apply", "apply"},
			{"api", "hudAccess.SetRelationMode", "mode"},
			{"api", "hudAccess.Relation", "relation"},
			{"api", "hudAccess.Status", "status"},
			{"api", "hudAccess.Caption", "caption"},
			{"api", "hudAccess.ShowCaption", "show"},
		}};
	}
	void Taken() override {
		ends.reset();
		since = 0.0f;
	}
	void Update(float dt) override {
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		// KT1 diplomacy updates the alliance matrix directly, without a TeamChanged event.
		if (std::any_of(paintedRoles.begin(), paintedRoles.end(), [this](const auto& p) { return Role(p.first) != p.second; }))
			ApplyColours();
		if (!ends || HudKit::Now() <= *ends) return;
		ends.reset();
		HudKit::Class("caption", "hidden", true);
	}
	int Event(const std::string& name) override {
		if (name == "original") original[static_cast<int>(ArgNumber(0))] = {ArgNumber(1), ArgNumber(2), ArgNumber(3)};   // DESIGN: argument places
		else if (name == "shutdown") for (const auto& [team, c]: original) Call("Spring.SetTeamColor", {static_cast<float>(team), c[0], c[1], c[2]});   // DESIGN: red, green, blue
		else if (name == "apply") Apply();
		else if (name == "mode") {
			relation = ArgBool(0) && !HudMatch::Replay();
			ApplyColours();
		}
		else if (name == "voice") Voice(ArgString(0), ArgString(1), ArgNumber(2, CAPTION_S));                            // DESIGN: argument place
		else if (name == "show") {
			Caption(ArgString(0), CAPTION_S);
			HudKit::Class("caption", "hidden", false);
		} else if (name == "caption") {
			if (!ends) return 0;
			lua_pushstring(L, text.c_str());
			return 1;
		} else if (name == "relation" || name == "status") {
			const auto* list = Palette();
			list = list == nullptr ? nullptr : list->Find(name);
			list = list == nullptr ? nullptr : list->Find(ArgString(0));
			return list == nullptr ? 0 : Push(Colour(*list));
		}
		return 0;
	}

private:
	static Rgb Colour(const Data::Node& n) {
		Rgb out{};
		for (size_t i = 0; i < out.size() && i < n.items.size(); ++i) out[i] = std::strtof(n.items[i].text.c_str(), nullptr);
		return out;
	}
	int Push(const Rgb& c) const {
		lua_createtable(L, static_cast<int>(c.size()), 0);
		for (size_t i = 0; i < c.size(); ++i) {
			lua_pushnumber(L, c[i]);
			lua_rawseti(L, -2, static_cast<int>(i) + 1);                                // DESIGN: the table under the value
		}
		return 1;
	}
	// the chosen palette; the colour-vision sets after the two plain ones
	const Data::Node* Palette() const {
		auto name = ProfileString("palette");
		if (name.empty()) name = "match";
		const auto* plain = HudData::Table("gamedata/palettes");
		const auto* sets = HudData::Table("gamedata/palettes_cvd");
		if (const auto* found = plain == nullptr ? nullptr : plain->Find(name)) return found;
		const auto* order = sets == nullptr ? nullptr : sets->Find("order");
		if (order != nullptr) for (const auto& k: order->items) if (k.text == name) return sets->Find(name);
		return plain == nullptr ? nullptr : plain->Find("match");
	}
	std::string_view Role(int team) const {
		const int mine = HudMatch::MyTeam();
		const bool neutral = team == gaia || HudMatch::IsOne(HudMatch::TeamParam(L, team, "mch_civilian"));
		return Core::HudPanels::TeamRole(team, mine, HudMatch::Allied(mine, team), neutral);
	}
	Rgb RelationColour(const Data::Node* palette, const std::string& role, int slot) const {
		using namespace Core::HudPanels;
		const auto* list = palette == nullptr ? nullptr : palette->Find("relation");
		const auto* entry = list == nullptr ? nullptr : list->Find(role);
		const Rgb fallback = role == "neutral" ? Rgb{0.87f, 0.72f, 0.53f} : role == "self" ? Rgb{0.25f, 0.85f, 0.3f}
			: role == "ally" ? Rgb{0.95f, 0.85f, 0.25f} : Rgb{0.9f, 0.25f, 0.2f};
		return RoleColour(entry ? Colour(*entry) : fallback, ProfileString(RoleKey(role).c_str()),
			ProfileString(("rel" + role).c_str()), slot ? ProfileString(RoleKey(role, slot).c_str()) : "");
	}
	// One writer for both modes. Changing any option calls Apply, and leaving relation mode uses today's palette.
	void ApplyColours() {
		const auto* palette = Palette();
		const auto* teams = palette == nullptr ? nullptr : palette->Find("teams");
		paintedRoles.clear();
		Core::HudPanels::RoleSlots slots;
		gaia = -1;
		size_t i = 0;
		for (const auto& army: HudMatch::Armies()) {
			if (army.gaia) {
				gaia = army.team;
				if (!relation && !original.contains(army.team)) continue;
			}
			const Rgb now{static_cast<float>(army.rgb[0]) / BYTE, static_cast<float>(army.rgb[1]) / BYTE, static_cast<float>(army.rgb[2]) / BYTE};   // DESIGN: red, green, blue
			const auto& own = original.try_emplace(army.team, now).first->second;
			auto c = army.gaia || teams == nullptr || teams->items.empty() ? own : Colour(teams->items[i % teams->items.size()]);
			if (relation) {
				const auto role = Role(army.team);
				paintedRoles.emplace(army.team, role);
				c = RelationColour(palette, std::string(role), slots.Next(role));
			}
			Call("Spring.SetTeamColor", {static_cast<float>(army.team), c[0], c[1], c[2]});   // DESIGN: red, green, blue
			if (!army.gaia) ++i;
		}
	}
	void Apply() {
		ApplyColours();
		const auto size = ProfileString("textsize");
		HudKit::Class("hud", "keylabels", !ProfileIs("keylabels", false));
		HudKit::Class("hud", "nokeylabels", ProfileIs("keylabels", false));
		HudKit::Class("hud", "text-large", size == "large");
		HudKit::Class("hud", "text-larger", size == "larger");
		HudKit::Class("caption", "hidden", true);
	}
	void Caption(const std::string& line, float seconds) {
		text = line;
		ends = HudKit::Now() + seconds;
		HudKit::Text("caption", Core::HudKit::Esc(line));
	}
	void Voice(const std::string& speaker, const std::string& line, float seconds) {
		if (!ProfileIs("captions", true) || line.empty()) return;
		Caption(speaker.empty() ? line : speaker + ": " + line, std::max(SHORTEST, seconds));
		HudKit::Class("caption", "hidden", hidden);
	}

	std::map<int, Rgb> original;           // the match's colours, before a palette replaced them
	std::map<int, std::string_view> paintedRoles;   // names returned by TeamRole are literals
	int gaia = -1;
	bool relation = false;
	std::string text;
	std::optional<float> ends;
	float since = 0.0f;
};

} // namespace

KT1_REGISTER_SYSTEM(HudAccess, 8081, HudAccess)

} // namespace KT1
