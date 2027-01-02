/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the themed controls and the keyboard focus ring (code/LuaUI/frontend/theme/th.lua).

#ifndef KT1_UI_FRONT_THEME_H
#define KT1_UI_FRONT_THEME_H

#include "FrontHost.h"

namespace KT1::Front {

struct DropSpec {
	std::vector<Value> values;
	Value cur;
	std::function<std::string(const Value&)> show;   // none: the value's text
	std::function<void(const Value&)> pick;
	bool disabled = false;
	std::string style;
	bool wrap = true;                    // cyclic in setup, clamped in Options
};

class Theme {
public:
	explicit Theme(Host& h): host(h) {}
	Fn rerender;
	std::string show;                   // brought into view in its kept list after the next render; empty: none
	std::string focus, menu;            // the focused control, the dropdown whose list is open; empty: none

	void Reset() { focus.clear(), menu.clear(), pending = false; }
	void KeepScroll(const std::string& list, const std::string& tab);
	void Begin();                       // a new render
	std::string Btn(const std::string& id, const std::string& text, const std::string& cls = {});
	std::string Chip(const std::string& id, const std::string& text, bool on);
	std::string Tab(const std::string& id, const std::string& text, bool on);
	std::string Drop(Pane& pane, const std::string& id, DropSpec spec);
	void Focusable(const std::string& id, const std::string& click = {});
	static std::string Layer() { return "<div id=\"th-layer\"></div>"; }
	void Apply();                       // after the markup is set
	void Update();                      // each frame: places an open list
	bool Key(int key, bool shift);
	const std::vector<std::string>& Order() const { return order; }

private:
	std::string Show(const DropSpec& d, const Value& v) const { return d.show ? d.show(v) : v.Text(); }
	static Value Cycle(const DropSpec& d, int by);
	bool ListKey(int key);
	bool TabKey(bool shift);
	bool Click(const std::string& id) const;
	void OpenList(Rml::Element& control, const DropSpec& d);
	void CloseList();
	void Render() const { if (rerender) rerender(); }

	Host& host;
	std::vector<std::string> order;
	std::map<std::string, std::string> enter;
	std::map<std::string, DropSpec> drops;
	int marked = 1;                     // the marked item of the open list, from 1
	bool pending = false;
	std::string placed;
	struct Scroll { std::string tab; float top; };
	std::map<std::string, Scroll> scrolls;
	bool restoreList = false, revealItem = false;
};

} // namespace KT1::Front

#endif
