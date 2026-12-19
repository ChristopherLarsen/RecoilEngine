/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontTheme.h"

#include "Game/KT1/Host/HudKit.h"

#include <algorithm>

namespace KT1::Front {

namespace {

// DESIGN: list margins and minimum readable width, in dp.
constexpr float EDGE = 8.0f, GAP = 4.0f, MIN_WIDTH = 256.0f, MAX_HEIGHT = 360.0f;

void Reveal(Rml::Element& list, Rml::Element& item) {
	const float y = item.GetAbsoluteTop() - list.GetAbsoluteTop();
	const float excess = y + item.GetOffsetHeight() - list.GetOffsetHeight();
	if (y < 0 || excess > 0) list.SetScrollTop(list.GetScrollTop() + (y < 0 ? y : excess));
}

std::string Px(float v) { return std::to_string(static_cast<int>(v)); }
std::string Themed(const char* base, const std::string& cls, const std::string& id, const std::string& text) {
	return std::string("<div class=\"") + base + (cls.empty() ? "" : " " + cls) + "\" id=\"" + id + "\">" + Esc(text) + "</div>";
}

} // namespace

void Theme::Begin() {
	order.clear();
	drops.clear();
	enter.clear();
}
void Theme::Focusable(const std::string& id, const std::string& click) {
	order.push_back(id);
	enter[id] = click.empty() ? id : click;
}
std::string Theme::Btn(const std::string& id, const std::string& text, const std::string& cls) {
	Focusable(id);
	return Themed("th-btn", cls, id, text);
}
std::string Theme::Chip(const std::string& id, const std::string& text, bool on) {
	Focusable(id);
	return Themed("th-chip", on ? "on" : "", id, text);
}
std::string Theme::Tab(const std::string& id, const std::string& text, bool on) {
	Focusable(id);
	return Themed("th-tab", on ? "on" : "", id, text);
}

Value Theme::Cycle(const DropSpec& d, int by) {
	const int n = static_cast<int>(d.values.size());
	int at = 0;
	for (int i = 0; i < n; ++i) if (d.values[i] == d.cur) at = i;
	return d.values[d.wrap ? (at + by + n) % n : std::clamp(at + by, 0, n - 1)];
}

std::string Theme::Drop(Pane& pane, const std::string& id, DropSpec spec) {
	const std::string style = spec.style.empty() ? "" : " style=\"" + spec.style + "\"";
	const std::string text = Esc(Show(spec, spec.cur));
	if (spec.disabled || spec.values.empty())
		return "<div class=\"th-drop disabled\" id=\"" + id + "\"" + style + "><div class=\"val\">" + text + "</div></div>";
	Focusable(id, id + "-open");
	const auto step = [this, id](int by) {
		const auto d = drops.find(id);
		if (d == drops.end()) return;
		const auto pick = d->second.pick;     // the pick renders, and that forgets this dropdown
		pick(Cycle(d->second, by));
	};
	pane.On(id + "-dn", [step] { step(-1); });
	pane.On(id + "-up", [step] { step(1); });
	// Owner bug 2026-12-19: opening or closing a list must not re-lay-out the screen. The list is an overlay in
	// th-layer, so only the control's class and the layer change here; no Render.
	pane.On(id + "-open", [this, id] {
		const auto d = drops.find(id);
		if (d == drops.end()) return;
		const bool close = menu == id;
		CloseList();
		if (close) return;
		menu = id;
		marked = 1;
		for (size_t k = 0; k < d->second.values.size(); ++k) if (d->second.values[k] == d->second.cur) marked = static_cast<int>(k) + 1;
		if (auto* f = focus.empty() ? nullptr : host.El(focus)) f->SetClass("kf", false);
		focus = id;
		if (auto* e = host.El(id)) { e->SetClass("open", true); e->SetClass("kf", true); }
		pending = true;   // placed after layout by the per-frame update
		placed.clear();
	});
	const bool arrows = spec.arrows;
	drops[id] = std::move(spec);
	// Owner bug 2026-12-19: no step arrows where the spec says so (Options); the value fills the control.
	const std::string arr = arrows ? "<div class=\"arr\" id=\"" + id + "-dn\">&lt;</div><div class=\"arr r\" id=\"" + id + "-up\">&gt;</div>" : "";
	const std::string valStyle = arrows ? "" : " style=\"margin-left: 0dp; margin-right: 0dp; padding-right: 30dp;\"";
	const std::string chevStyle = arrows ? "" : " style=\"right: 12dp;\"";
	return std::string("<div class=\"th-drop") + (menu == id ? " open" : "") + "\" id=\"" + id + "\"" + style + ">" + arr + "<div class=\"val\" id=\""
		+ id + "-open\"" + valStyle + ">" + text + "<span class=\"chev\"" + chevStyle + "></span></div></div>";
}

// an open list is drawn in the screen's top layer, under or above its control; a click anywhere else closes it
void Theme::OpenList(Rml::Element& control, const DropSpec& d) {
	auto* layer = host.El("th-layer");
	if (layer == nullptr) return;
	const auto view = HudKit::ViewSize();
	const float dp = HudKit::DpRatio();
	const float edge = EDGE * dp, gap = GAP * dp;
	const float width = std::min(std::max(control.GetOffsetWidth(), MIN_WIDTH * dp), view.width - 2 * edge);
	const float left = std::clamp(control.GetAbsoluteLeft(), edge, std::max(edge, view.width - edge - width));
	const float below = control.GetAbsoluteTop() + control.GetOffsetHeight() + gap;
	const float above = control.GetAbsoluteTop() - gap;
	const float room = view.height - below - edge;
	const bool up = room < MAX_HEIGHT * dp && above - edge > room;
	const float limit = std::min(MAX_HEIGHT * dp, up ? above - edge : room);
	// Anchor above by the bottom edge so wrapped labels cannot overlap the control.
	const auto position = up ? "bottom: " + Px(view.height - above) : "top: " + Px(below);
	std::string markup = "<div class=\"th-catch\" id=\"th-catch\"></div><div class=\"th-menu\" id=\"th-picks\" style=\"left: " + Px(left) + "px; " + position
		+ "px; max-height: " + Px(limit) + "px; width: " + Px(width) + "px;\">";
	revealItem = true;
	for (size_t k = 0; k < d.values.size(); ++k) {
		const int item = static_cast<int>(k) + 1;
		markup += std::string("<div class=\"it") + (d.values[k] == d.cur ? " on" : "") + (item == marked ? " hi" : "") + "\" id=\"" + menu + "-m" + std::to_string(item)
			+ "\">" + Esc(Show(d, d.values[k])) + "</div>";
	}
	layer->SetInnerRML(markup + "</div>");
	for (size_t k = 0; k < d.values.size(); ++k) {
		OnClick(host.El(menu + "-m" + std::to_string(k + 1)), [this, pick = d.pick, v = d.values[k]] {
			menu.clear();
			pick(v);
		});
	}
	OnClick(host.El("th-catch"), [this] { CloseList(); });
}

// closes the open list in place: no re-render, so nothing under it moves
void Theme::CloseList() {
	if (menu.empty()) return;
	if (auto* e = host.El(menu)) e->SetClass("open", false);
	if (auto* layer = host.El("th-layer")) layer->SetInnerRML("");
	menu.clear();
	pending = false;
	placed.clear();
}

void Theme::Apply() {
	if (!focus.empty()) {
		if (auto* e = host.El(focus)) e->SetClass("kf", true);
		else focus.clear();
	}
	if (!drops.contains(menu)) menu.clear();
	pending = !menu.empty();                 // drawn once the new markup has its layout
	placed.clear();
}
// A render replaces each list. Restore its position after layout, before anchoring a dropdown.
void Theme::KeepScroll(const std::string& list, const std::string& tab) {
	auto* old = host.El(list);
	auto& scroll = scrolls[list];
	scroll.top = old && tab == scroll.tab ? old->GetScrollTop() : 0.0f;
	scroll.tab = tab;
	restoreList = true;
}

void Theme::Update() {
	if (restoreList) {
		for (const auto& [id, scroll]: scrolls) {
			auto* list = host.El(id);
			if (!list) continue;
			if (list->GetOffsetHeight() <= 0) return;
			list->SetScrollTop(scroll.top);
			if (!focus.empty()) {
				auto* e = host.El(focus);
				for (auto* parent = e; parent; parent = parent->GetParentNode()) {
					if (parent == list) { Reveal(*list, *e); break; }
				}
			}
		}
		restoreList = false;
	}
	if (!pending) return;
	if (revealItem) {
		auto* list = host.El("th-picks");
		auto* item = host.El(menu + "-m" + std::to_string(marked));
		if (list && item && item->GetOffsetHeight() > 0) {
			Reveal(*list, *item);
			revealItem = false;
		}
	}
	const auto d = drops.find(menu);
	if (d == drops.end()) {
		pending = false;
		return;
	}
	auto* e = host.El(menu);
	if (e == nullptr || e->GetOffsetWidth() <= 0.0f || e->GetOffsetHeight() <= 0.0f) return;
	std::string key = menu;
	for (const float v: {e->GetAbsoluteLeft(), e->GetAbsoluteTop(), e->GetOffsetWidth(), e->GetOffsetHeight()}) key += HudKit::Number(v, ",%.1f");
	if (key == placed) return;
	placed = key;
	OpenList(*e, d->second);
}

bool Theme::Click(const std::string& id) const {
	auto* e = host.El(id);
	if (e == nullptr) return false;
	e->Click();
	return true;
}
bool Theme::ListKey(int key) {
	if (key == Key::ESC) {
		menu.clear();
		Render();
		return true;
	}
	const auto d = drops.find(menu);
	if (d == drops.end()) return false;
	const int n = static_cast<int>(d->second.values.size());
	if (Key::Up(key) || Key::Down(key)) {
		marked = std::clamp(marked + (Key::Up(key) ? -1 : 1), 1, n);
		Render();
		return true;
	}
	if (key != Key::ENTER && key != Key::SPACE) return false;
	menu.clear();
	if (marked < 1 || marked > n) {
		Render();
		return true;
	}
	const auto pick = d->second.pick;
	const Value v = d->second.values[marked - 1];
	pick(v);
	return true;
}
bool Theme::TabKey(bool shift) {
	const int n = static_cast<int>(order.size());
	if (n == 0) return false;
	int at = -1;
	for (int i = 0; i < n; ++i) if (order[i] == focus) at = i;
	at = shift ? (at <= 0 ? n - 1 : at - 1) : (at + 1) % n;
	focus = order[at];
	menu.clear();
	Render();
	if (auto* e = host.El(focus)) e->Focus();
	return true;
}
bool Theme::Key(int key, bool shift) {
	if (!menu.empty() && ListKey(key)) return true;
	if (key == Key::TAB) return TabKey(shift);
	if (focus.empty()) return false;
	if (key == Key::ENTER || key == Key::SPACE) {
		const auto e = enter.find(focus);
		return e != enter.end() && Click(std::string(e->second));
	}
	if (drops.contains(focus)) {
		if (Key::Left(key)) return Click(focus + "-dn");
		if (Key::Right(key)) return Click(focus + "-up");
	}
	if (key != Key::ESC) return false;
	focus.clear();
	Render();
	return true;
}

} // namespace KT1::Front
