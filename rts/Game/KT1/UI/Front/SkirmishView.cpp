/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The skirmish setup's markup: header, maps, preview and info, armies, options, footer.

#include "ScreenSkirmish.h"

#include "Game/KT1/Host/HudKit.h"

#include <algorithm>
#include <cmath>

namespace KT1::Front {

namespace F = Core::Front;

namespace {

using std::to_string;
constexpr const char* DOT = "  \xC2\xB7  ";

// DESIGN: leave room for the header and footer, even when the HUD is enlarged.
int ColumnHeight() { return std::max(540, int(HudKit::ViewSize().height / HudKit::DpRatio()) - 164); }
bool Compact() { return HudKit::ViewSize().width < 1900.0f * HudKit::DpRatio(); }
std::string Dp(int n) { return to_string(n) + "dp;"; }
std::string Percent(float v) { return HudKit::Number(v * 100.0f, "%.2f") + "%"; }   // DESIGN: a share in percent
std::string Capital(std::string s) {
	if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
	return s;
}
std::string Count(int n) { return T("skirmish.armies", {{"n", to_string(n)}}); }

} // namespace

std::string Occupant(const std::string& id) {
	static const std::map<std::string, std::string> words = {{"Me", "me"}, {"AI Normal", "ai_normal"}, {"AI Cheating", "ai_cheating"}, {"Remote", "remote"},
		{"Open", "open"}, {"Closed", "closed"}};
	const auto w = words.find(id);
	return w == words.end() ? id : T("skirmish.occ." + w->second);
}
std::string SizeName(const std::string& id) {
	for (const char* known: {"Small", "Medium", "Large", "Huge", "unknown"}) if (id == known) return T("skirmish.size." + F::Lower(id));
	return id;
}

std::string Skirmish::ShortMap() const {
	const auto* m = MapInfo();
	return m == nullptr ? "?" : F::ShortName(m->name);
}
std::string Skirmish::RestrictionLabel(const std::string& preset) const {
	if (preset == "none") return T("skirmish.preset.none");
	if (preset == "no experimentals") return T("skirmish.preset.no_experimentals");
	if (preset == "tier 1 only") return T("skirmish.preset.tier1_only");
	if (preset == "tiers 1-2") return T("skirmish.preset.tiers12");
	return Capital(preset);
}
std::string Skirmish::ChangedMark(bool changed) const {
	return changed ? "<span class=\"th-changed\">" + TE("skirmish.changed") + "</span>" : std::string();
}
std::string Skirmish::ShownChoice(const Row& o, const Value& v) const {
	for (const auto& c: o.choices) if (c.value == v) return c.text.empty() ? v.Text() : T(c.text, One(v.Text()));
	return v.Text();
}

std::string Skirmish::Header() const {
	return "<div class=\"sk-head\"><span class=\"th-h1\">" + TE("skirmish.title") + "</span><span class=\"th-brand sk-brand\">" + TE("skirmish.brand")
		+ "</span><span class=\"th-help sk-sub\" id=\"sk-title\">" + Esc(ShortMap() + DOT + Count(setup.cfg.Armies())) + "</span><div class=\"sk-gt\"><span class=\"th-label\">"
		+ TE("skirmish.game_title") + "</span><div class=\"th-well sk-gtw\"><input id=\"sk-gtitle\" type=\"text\" maxlength=\"40\" value=\""
		+ Esc(setup.cfg.title ? *setup.cfg.title : T("skirmish.default_title")) + "\"/></div></div></div>";
}

std::string Skirmish::Chips(const std::string& key, const std::string& prefix, const std::vector<std::pair<std::string, std::string>>& values, const std::string& now) {
	std::string t = "<div class=\"sk-chips\">";
	int n = 0;
	for (const auto& [value, label]: values) {
		const auto id = prefix + to_string(++n);
		t += th.Chip(id, label, value == now);
		host.screen.On(id, [this, key, v = value] { SetFilter(key, v); });
	}
	return t + "</div>";
}
std::string Skirmish::MapColumn() {
	std::string t = "<div class=\"sk-col sk-left\"><div class=\"th-glass sk-maps\"><div class=\"th-h2\">" + TE("skirmish.maps")
		+ "</div><div class=\"th-well sk-search\" id=\"sk-search-row\"><span class=\"th-label\">" + TE("skirmish.find")
		+ "</span><input id=\"sk-search\" type=\"text\" maxlength=\"30\" value=\"" + Esc(filter.text) + "\"/></div>";
	t += Chips("players", "sk-fp", {{"Any", T("skirmish.filter.players_any")}, {"2", "2"}, {"3-4", "3-4"}, {"5+", "5+"}}, filter.players);
	t += Chips("size", "sk-fs", {{"Any", T("skirmish.filter.size_any")}, {"Small", T("skirmish.size.small")}, {"Medium", T("skirmish.size.medium")},
		{"Large", T("skirmish.size.large")}, {"Huge", T("skirmish.size.huge")}}, filter.size);
	t += Chips("ai", "sk-fa", {{"Any", T("skirmish.filter.ai_all")}, {"AI-ready", T("skirmish.filter.ai_ready")}}, filter.ai);
	t += Chips("kind", "sk-fk", {{"Any", T("skirmish.filter.kind_any")}, {"Official", T("skirmish.filter.kind_official")}, {"Custom", T("skirmish.filter.kind_custom")}}, filter.kind);
	t += "<div class=\"th-label sk-count\" id=\"sk-count\"></div><div class=\"sk-list\" id=\"sk-maplist\"></div>";
	th.Focusable("sk-maplist");
	t += th.Btn("sk-random", T("skirmish.random_map"), "wide sk-rnd") + "</div></div>";
	host.screen.On("sk-random", [this] { RandomMap(); });
	return t;
}
std::string Skirmish::MapRow(const F::Map& m, int number) const {
	std::string meta = T("skirmish.no_map_data");
	if (m.sizeKm != 0) {
		const auto km = to_string(m.sizeKm), size = SizeName(F::SizeClass(&m));
		meta = (m.biome.empty() ? T("skirmish.map_word") : Capital(m.biome)) + DOT + T("skirmish.km", Two(km, km)) + DOT
			+ (m.aiReady ? size : T("skirmish.size_no_ai", One(size)));
	}
	return std::string("<div class=\"sk-mrow") + (m.name == setup.cfg.map ? " on" : "") + "\" id=\"sk-map" + to_string(number) + "\"><span class=\"nm\">" + Esc(F::ShortName(m.name))
		+ "</span><span class=\"pl\">" + Esc(Count(m.maxOpponents + 1)) + "</span><div class=\"meta\">" + Esc(meta) + "</div></div>";
}
void Skirmish::RenderMaps() {
	const auto rows = Rows();
	std::string t;
	int n = 0;
	for (const auto* m: rows) {
		t += MapRow(*m, ++n);
		list.On("sk-map" + to_string(n), [this, name = m->name] { SelectMap(name); });
	}
	if (rows.empty()) t = "<div class=\"sk-mrow dim\">" + TE("skirmish.no_match_filters") + "</div>";
	list.Html(t);
	n = 0;
	for (const auto* m: rows) {                // a double click picks the map and puts the focus on Start
		Listen(host.El("sk-map" + to_string(++n)), "dblclick", [this, name = m->name](Rml::Event&) {
			SelectMap(name);
			th.focus = "sk-start";
			Render();
		});
	}
	if (auto* e = host.El("sk-count"))
		e->SetInnerRML(rows.empty() ? T("skirmish.no_match") : T("skirmish.maps_available", Two(to_string(rows.size()), to_string(host.data.Catalog().maps.size()))));
}

// the map's start positions as shares of its size; without them a schematic on an ellipse
std::vector<std::array<float, 2>> Skirmish::Starts(bool& real) const {
	const auto* m = MapInfo();
	std::vector<std::array<float, 2>> out;
	real = m != nullptr && !m->starts.empty() && m->size != 0;
	if (real) {
		for (const auto& p: m->starts) out.push_back({p[0] / m->size, p[1] / m->size});
		return out;
	}
	for (int i = 0; i < setup.cfg.Count(); ++i) {
		const float a = static_cast<float>(i) / setup.cfg.Count() * Look::TURN - Look::QUARTER;
		out.push_back({0.5f + std::cos(a) * Look::WIDE, 0.5f + std::sin(a) * Look::TALL});   // DESIGN: the middle
	}
	return out;
}
std::string Skirmish::Rings(const std::vector<std::array<float, 2>>& spots) {
	std::map<int, int> occupant;              // position -> slot, a later slot wins
	for (int i = 0; i < setup.cfg.Count(); ++i) {
		const auto& s = setup.cfg.slots[i];
		if (s.Army()) occupant[s.start == 0 ? i + 1 : s.start] = i;
	}
	std::string t;
	for (int k = 1; k <= static_cast<int>(spots.size()); ++k) {
		const auto o = occupant.find(k);
		const bool taken = o != occupant.end(), mine = taken && o->second == selected;
		std::string style;
		if (taken) {
			const std::string hex = F::ColourOf(setup.cfg.slots[o->second].colour, o->second + 1).hex;
			style = " border-color: " + hex + "; color: " + hex + ";";
		}
		t += std::string("<div class=\"sk-ring") + (taken ? " taken" : " free") + (mine ? " sel" : "") + "\" id=\"sk-st" + to_string(k) + "\" style=\"left: "
			+ Percent(spots[k - 1][0]) + "; top: " + Percent(spots[k - 1][1]) + ";" + style + "\">" + (taken ? to_string(o->second + 1) : "")
			+ (mine ? "<div class=\"pip\"></div>" : "") + "</div>";
		host.screen.On("sk-st" + to_string(k), [this, k] { Place(k); });
	}
	return t;
}
std::string Skirmish::Preview() {
	const auto* m = MapInfo();
	bool real = false;
	const auto spots = Starts(real);
	const bool picture = m != nullptr && !m->preview.empty() && Facts::Exists(m->preview);
	// DESIGN: keep the preview square and inside its column.
	const int side = std::min({592, int(HudKit::ViewSize().width * 0.36f / HudKit::DpRatio()) - 36, ColumnHeight() - 236});
	std::string t = "<div class=\"th-glass sk-prev\" style=\"height: " + Dp(side + 36) + "\"><div class=\"sk-sq\" style=\"width: " + Dp(side)
		+ " height: " + Dp(side) + " margin-left: " + Dp(-side / 2) + "\">";
	if (picture) t += "<img src=\"../../" + m->preview + "\" class=\"sk-img\"/>";
	t += "<div class=\"sk-grid\"></div>";
	if (m != nullptr && m->size != 0)
		for (const auto& p: m->resources) t += "<div class=\"sk-res\" style=\"left: " + Percent(p[0] / m->size) + "; top: " + Percent(p[1] / m->size) + ";\"></div>";
	t += Rings(spots) + "</div></div><div class=\"sk-legend\"><span class=\"sk-key res\"></span>" + TE("skirmish.legend_resource") + "<span class=\"sk-key ring\"></span>"
		+ TE("skirmish.legend_start", One(to_string(selected + 1)));
	std::string note;
	if (!picture) note += T("skirmish.note.no_image") + " ";
	if (!real) note += T("skirmish.note.schematic") + " ";
	if (!note.empty()) t += "  <span class=\"th-warn\">" + Esc(note) + "</span>";
	return t + "</div>";
}
std::string Skirmish::Info() const {
	const auto* m = MapInfo();
	const auto cell = [](const std::string& label, const std::string& value, bool wide = false) {
		return std::string("<div class=\"sk-cell") + (wide ? " wide" : "") + "\"><div class=\"th-label\">" + label + "</div><div class=\"th-num\">" + Esc(value) + "</div></div>";
	};
	std::string size = T("skirmish.info.not_given"), version = "?", ai, text = T("skirmish.info.no_description");
	if (m != nullptr) {
		const auto km = to_string(m->sizeKm);
		if (m->sizeKm != 0) size = T("skirmish.info.size_fmt", {{"1", km}, {"2", km}, {"3", SizeName(F::SizeClass(m))}});
		version = !m->version.empty() ? m->version : F::VersionOf(m->name);
		if (version.empty()) version = T("skirmish.info.not_given_lc");
		ai = !m->aiReady ? T("skirmish.info.ai_untested") : !m->aiNotes.empty() ? m->aiNotes : T("skirmish.info.ai_ready");
		text = m->description.empty() ? m->label : m->description;
	}
	return "<div class=\"th-glass sk-info\">" + cell(T("skirmish.info.map"), ShortMap()) + cell(T("skirmish.info.size"), size, true)
		+ cell(T("skirmish.info.armies"), T("skirmish.info.armies_of", Two(to_string(setup.cfg.Count()), m == nullptr ? "?" : to_string(m->maxOpponents + 1))))
		+ cell(T("skirmish.info.version"), version) + cell(T("match.rated.label"), T(Facts::Rated(setup.cfg) ? "match.rated.yes" : "match.rated.no"))
		+ "<div class=\"sk-desc th-help\">" + Esc(text) + "<span class=\"th-label sk-ainote\">" + Esc(ai) + "</span></div></div>";
}

std::string Skirmish::SlotDrops(int i) {
	const auto& s = setup.cfg.slots[i];
	const auto sl = "sl" + to_string(i + 1);
	std::string t;
	if (s.kind == "me") t = "<div class=\"sk-you\">" + TE("skirmish.you") + "</div>";
	else {
		DropSpec d;
		d.values = {Value("Me"), Value("AI Normal"), Value("AI Cheating"), Value("Remote"), Value("Open"), Value("Closed")};
		d.cur = Value(s.Occupant());
		d.show = [](const Value& v) { return Occupant(v.s); };
		d.pick = [this, i](const Value& v) { setup.SetOccupant(i, v.s), Changed(); };
		d.style = "width: " + Dp(Compact() ? 132 : Look::OCCUPANT);
		t = th.Drop(host.screen, sl + "o", std::move(d));
	}
	DropSpec faction;
	for (const auto& side: host.data.Catalog().sides) faction.values.emplace_back(side);
	faction.values.emplace_back("Random");
	faction.cur = Value(s.faction);
	faction.disabled = !s.Army();
	faction.show = [](const Value& v) { return v.s == "Random" ? T("skirmish.faction_random") : v.s; };
	faction.pick = [this, i](const Value& v) { setup.cfg.slots[i].faction = v.s, Changed(); };
	faction.style = "width: " + Dp(Compact() ? 130 : Look::FACTION);
	t += th.Drop(host.screen, sl + "f", std::move(faction));
	DropSpec team;
	for (int k = 1; k <= setup.cfg.Count(); ++k) team.values.emplace_back(k);
	team.cur = Value(s.team == 0 ? i + 1 : s.team);
	team.disabled = !s.Army();
	team.show = [](const Value& v) { return T("skirmish.team", One(v.Text())); };
	team.pick = [this, i](const Value& v) { setup.cfg.slots[i].team = v.Int(1), Changed(); };
	team.style = "width: " + Dp(Compact() ? 96 : Look::TEAM);
	return t + th.Drop(host.screen, sl + "t", std::move(team));
}
std::string Skirmish::SlotColour(int i) {
	const auto& s = setup.cfg.slots[i];
	if (!s.Army())
		return "<div class=\"th-swatch none\"></div><div class=\"sk-cname th-dim\">" + TE(s.kind == "closed" ? "skirmish.occ.closed" : "skirmish.occ.open") + "</div>";
	const auto& c = F::ColourOf(s.colour, i + 1);
	const bool named = s.kind != "ai";        // a computer army's row has its level there; the swatch still names the colour
	const auto id = "sl" + to_string(i + 1) + "c";
	th.Focusable(id);
	host.screen.On(id, [this, i] {
		palette = palette == i ? -1 : i;
		Render();
	});
	return "<div class=\"th-swatch\" id=\"" + id + "\" style=\"background-color: " + c.hex + ";\" title=\"" + c.name + "\"></div>" + (named ? std::string("<div class=\"sk-cname\">") + c.name + "</div>" : std::string());
}
// each computer army's own level or style (AI-009); the AI tab's row sets them all
std::string Skirmish::SlotLevel(int i) {
	const auto& s = setup.cfg.slots[i];
	if (s.kind != "ai") return {};
	DropSpec d;
	for (const char* level: F::AI_LEVEL_NAMES) d.values.emplace_back(level);
	d.cur = Value(s.level.empty() ? "standard" : s.level);
	d.show = [](const Value& v) { return T("skirmish.level." + v.s); };
	d.pick = [this, i](const Value& v) { setup.cfg.slots[i].level = v.s, Changed(); };
	d.style = "width: " + Dp(Look::LEVEL) + (Compact() ? " position: absolute; top: 34dp; left: 78dp;" : "");
	return th.Drop(host.screen, "sl" + to_string(i + 1) + "l", std::move(d));
}
std::string Skirmish::SlotName(int i) {
	const auto& s = setup.cfg.slots[i];
	if (s.kind != "ai") return {};
	const auto id = "sl" + to_string(i + 1) + "n";
	th.Focusable(id);
	host.screen.On(id, [this, i] {
		setup.cfg.slots[i].name = F::NextAiName(setup.cfg.slots[i].name);
		Changed();
	});
	return std::string("<div class=\"sk-ainame\"") + (Compact() ? " style=\"left: 212dp;\"" : "") + " id=\"" + id + "\" title=\"" + TE("skirmish.ai_rename") + "\">" + Esc(s.name.empty() ? T("skirmish.ai_default") : s.name) + "</div>";
}
// a direct pick; a colour another army holds is greyed and cannot be taken
std::string Skirmish::Palette(int i) {
	if (palette != i) return {};
	const auto& slots = setup.cfg.slots;
	std::string t = "<div class=\"sk-pal\"><span class=\"th-label\">" + TE("skirmish.colour") + "</span>";
	for (int k = 1; k <= F::MOST_ARMIES; ++k) {
		const auto& c = F::COLOURS[k - 1];
		bool taken = false;
		for (int j = 0; j < setup.cfg.Count(); ++j) taken = taken || (j != i && slots[j].Army() && (slots[j].colour == 0 ? j + 1 : slots[j].colour) == k);
		const auto id = "pk" + to_string(k);
		t += std::string("<div class=\"th-swatch") + (taken ? " off taken" : "") + (slots[i].colour == k ? " cur" : "") + "\" id=\"" + id + "\" style=\"background-color: "
			+ c.hex + ";\" title=\"" + (taken ? T("skirmish.colour_in_use", One(c.name)) : std::string(c.name)) + "\"></div>";
		if (taken) continue;
		th.Focusable(id);
		host.screen.On(id, [this, i, k] {
			setup.cfg.slots[i].colour = k;
			palette = -1;
			Changed();
		});
	}
	return t + "<span class=\"th-help sk-palname\">" + Esc(F::ColourOf(slots[i].colour, i + 1).name) + "</span></div>";
}
std::string Skirmish::SlotRow(int i) {
	const auto& s = setup.cfg.slots[i];
	const auto id = "slrow" + to_string(i + 1);
	std::string t = std::string("<div class=\"th-row sk-slot") + (s.kind == "closed" ? " closed" : "") + (i == selected ? " sel" : "") + "\" id=\"" + id + "\"><div class=\"n\" title=\""
		+ TE("skirmish.start_position") + "\">" + to_string(i + 1) + "<span class=\"at\">" + (s.Army() ? "@" + to_string(s.start == 0 ? i + 1 : s.start) : "") + "</span></div>";
	th.Focusable(id);
	host.screen.On(id, [this, i] {
		if (selected == i) return;
		selected = i;
		Render();
	});
	t += SlotDrops(i);
	t += SlotColour(i);
	t += SlotLevel(i);
	t += SlotName(i) + "</div>";
	return t + Palette(i);
}
// the player's seat (an army, or watch only) and what fills the open slots
std::string Skirmish::Seats() {
	std::string t = "<div class=\"sk-chips\">" + th.Chip("sk-watch", T("skirmish.watch_only"), setup.cfg.watch) + th.Chip("sk-fill", T("skirmish.fill_ai"), false)
		+ th.Chip("sk-clear", T("skirmish.clear_ai"), false);
	host.screen.On("sk-watch", [this] { Watch(); });
	host.screen.On("sk-fill", [this] { setup.FillWithAi(), Changed(); });
	host.screen.On("sk-clear", [this] { setup.ClearAi(), Changed(); });
	return t + (setup.cfg.watch ? "<span class=\"th-help sk-hint\">" + TE("skirmish.watching") + "</span>" : std::string()) + "</div>";
}
std::string Skirmish::Armies() {
	// DESIGN: let crowded armies scroll independently of the options below.
	const int rows = (Compact() ? 72 : Look::SLOT_ROW) * setup.cfg.Count();
	const int height = std::min(ColumnHeight() / 2, Look::SLOTS_FRAME + rows + (palette >= 0 ? Look::PALETTE : 0));
	std::string t = "<div class=\"sk-col sk-right\"><div class=\"th-glass sk-armies\" id=\"sk-armies\" style=\"height: " + Dp(height) + "\"><div class=\"th-h2\">" + TE("skirmish.armies_title")
		+ "<span class=\"th-help sk-hint\">" + TE("skirmish.armies_hint") + "</span></div>" + Seats();
	for (int i = 0; i < setup.cfg.Count(); ++i) t += SlotRow(i);
	return t + "</div>" + Options(ColumnHeight() - Look::SPACE - height) + "</div>";
}

std::string Skirmish::RestrictionControl(const std::string& id, const Value& v) {
	const auto label = RestrictionLabel(v.Text());
	const auto shown = !setup.cfg.CustomRestrictions() ? label : v.Text() == "none" ? T("skirmish.filter.custom") : T("skirmish.restr.shown_custom", One(label));
	host.screen.On(id, [this] { OpenRestrictions(); });
	return "<span class=\"sk-shown\">" + Esc(shown) + "</span>" + th.Btn(id, T("skirmish.restr.choose"));
}
std::string Skirmish::OptionRowMarkup(int number, const Row& o) {
	const Value v = setup.cfg.options[o.key];
	const auto id = "go" + to_string(number);
	bool changed = !(v == o.def);
	std::string control;
	if (o.choices.empty()) {
		control = RestrictionControl(id, v);
		changed = v.Text() != "none" || setup.cfg.CustomRestrictions();
	} else {
		DropSpec d;
		for (const auto& c: o.choices) d.values.push_back(c.value);
		d.cur = v;
		d.show = [this, &o](const Value& x) { return ShownChoice(o, x); };
		d.pick = [this, key = o.key](const Value& x) { setup.SetOption(key, x), Changed(); };
		control = th.Drop(host.screen, id, std::move(d));
	}
	return "<div class=\"th-row sk-opt\" id=\"gor" + to_string(number) + "\"><div class=\"k\">" + Esc(RowText(o, o.label)) + ChangedMark(changed) + "</div><div class=\"sk-ctl\">"
		+ control + "</div><div class=\"th-help sk-ohelp\">" + Esc(RowText(o, o.help)) + "</div></div>";
}
std::string Skirmish::MapOptionRows() {
	const auto* m = MapInfo();
	std::string t;
	int n = 0;
	if (m != nullptr) for (const auto& o: m->options) {
		const auto set = setup.cfg.mapOptions.find(o.key);
		const Value v = set == setup.cfg.mapOptions.end() ? Value(o.def) : set->second;
		DropSpec d;
		for (const auto& [key, label]: o.values) d.values.emplace_back(key);
		d.cur = v;
		d.show = [values = o.values](const Value& x) {
			for (const auto& [key, label]: values) if (key == x.Text()) return label;
			return x.Text();
		};
		d.pick = [this, key = o.key](const Value& x) { setup.cfg.mapOptions[key] = x, Changed(); };
		const auto number = to_string(++n);
		t += "<div class=\"th-row sk-opt\" id=\"mor" + number + "\"><div class=\"k\">" + Esc(o.label) + ChangedMark(!(v == Value(o.def))) + "</div><div class=\"sk-ctl\">"
			+ th.Drop(host.screen, "mo" + number, std::move(d)) + "</div><div class=\"th-help sk-ohelp\">" + Esc(o.desc.empty() ? T("skirmish.map_option_default") : o.desc) + "</div></div>";
	}
	return t.empty() ? "<div class=\"th-help\" style=\"padding: 10dp 2dp;\">" + TE("skirmish.no_map_options") + "</div>" : t;
}
std::string Skirmish::Options(int height) {
	const auto* m = MapInfo();
	std::string t = "<div class=\"th-glass sk-opts\" style=\"height: " + Dp(height) + "\"><div class=\"th-tabs\">";
	for (const std::string g: {"Team", "Game", "AI", "Map"}) {
		const auto label = g == "Map" ? T("skirmish.tab_map_count", One(to_string(m == nullptr ? 0 : m->options.size()))) : T("skirmish.tab." + F::Lower(g));
		t += th.Tab("sk-tab-" + g, label, tab == g);
		host.screen.On("sk-tab-" + g, [this, g] {
			help.clear();
			tab = g;
			Render();
		});
	}
	t += "</div><div class=\"sk-olist\" id=\"sk-right\" style=\"height: " + Dp(height - Look::FRAME - Look::TABS - Look::HELP) + "\">";
	if (tab == "Map") t += MapOptionRows();
	else {
		int n = 0;
		for (const auto& o: setup.Options()) if (++n; o.group == tab) t += OptionRowMarkup(n, o);
	}
	return t + "</div><div class=\"sk-help th-help\" id=\"sk-help\">" + Esc(help.empty() ? T("skirmish.help_default") : help) + "</div></div>";
}

std::string Skirmish::Standing() const {
	return T(setup.cfg.Option("spawn") == "fixed" ? "skirmish.status_placed" : "skirmish.status_drawn", {{"n", to_string(setup.cfg.Armies())}, {"map", ShortMap()}});
}
std::string Skirmish::Footer(const std::string& why) {
	std::string status = !message.empty() ? message : why;
	const bool bad = !status.empty();
	if (!bad) status = Standing();
	host.screen.On("sk-start", [this] { Start(); });
	host.screen.On("sk-back", [this] { host.Back(); });
	std::string t = std::string("<div class=\"sk-foot\"><div class=\"sk-status") + (bad ? " th-warn" : " th-dim") + "\" id=\"sk-msg\">" + Esc(status) + "</div><div class=\"sk-cta\">";
	t += th.Btn("sk-back", T("skirmish.back"), "cta");
	return t + th.Btn("sk-start", T("skirmish.start"), why.empty() ? "cta primary" : "cta disabled") + "</div></div>";
}

// the help line of the row under the pointer: the option's line and the current value's
void Skirmish::Hook(const std::string& row, const std::string& text) {
	const Fn show = [this, text] {
		help = text;
		if (auto* h = host.El("sk-help")) h->SetInnerRML(Esc(text));
	};
	hooks[row] = show;
	Listen(host.El(row), "mouseover", [show](Rml::Event&) { show(); });
}
void Skirmish::BindHelp() {
	int n = 0;
	for (const auto& o: setup.Options()) {
		if (++n; o.group != tab) continue;
		const auto label = RowText(o, o.label);
		const Value v = setup.cfg.options[o.key];
		std::string now;
		for (const auto& c: o.choices) if (c.value == v && !c.help.empty()) now = RowText(o, c.help);
		Hook("gor" + to_string(n), now.empty() ? T("skirmish.help_line", Two(label, RowText(o, o.help))) : T("skirmish.help_line_now", Two(label, now)));
	}
	const auto* m = MapInfo();
	if (tab != "Map" || m == nullptr) return;
	n = 0;
	for (const auto& o: m->options) Hook("mor" + to_string(++n), T("skirmish.help_line", Two(o.label, o.desc.empty() ? T("skirmish.map_option_default") : o.desc)));
}

// each part is built before the next: the controls' order is the focus order
void Skirmish::Render() {
	setup.ResizeSlots();
	th.Begin();
	const auto why = Invalid();
	th.KeepScroll("sk-right", tab);
	th.KeepScroll("sk-armies", "armies");
	th.KeepScroll("sk-maplist", filter.players + "/" + filter.size + "/" + filter.ai + "/" + filter.kind + "/" + filter.text);   // another choice of maps starts at the top
	std::string t = std::string("<div class=\"th-screen") + (Compact() ? " sk-compact" : "") + "\" id=\"sk-root\">" + Header();
	t += MapColumn();
	t += "<div class=\"sk-col sk-mid\">" + Preview() + Info() + "</div>";
	t += Armies();
	t += Footer(why) + Theme::Layer() + "</div>";
	host.screen.Html(t);
	message.clear();
	RenderMaps();
	BindHelp();
	th.Apply();
	host.TextField("sk-search", [this](const std::string& v) {
		filter.text = v;
		RenderMaps();
	});
	host.TextField("sk-gtitle", [this](const std::string& v) {
		setup.cfg.title = v;
		Remember();
	});
}

} // namespace KT1::Front
