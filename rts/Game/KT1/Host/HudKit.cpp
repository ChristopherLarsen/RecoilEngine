/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudKit.h"
#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/HudKit/Kept.h"
#include "Game/KT1/UI/HudHost/Handler.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/UI/GuiHandler.h"
#include "Game/UI/MouseHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Net/Protocol/NetProtocol.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Config/ConfigHandler.h"
#include "System/GlobalConfig.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"
#include "System/Net/PackPacket.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core/StyleSheetSpecification.h>

#include <cstdlib>
#include <utility>

namespace KT1::HudKit {
namespace {

constexpr const char* HUD = "hud";

// Track the actual controllers, not mod options. A LuaUI reload can destroy
// the document without releasing every widget. Observer pointers then expire.
Rml::ObserverPtr<Rml::Element> ordersDocument, buildDocument;

// a search by id walks the whole document, and the panels ask for the same elements every frame
Core::HudKit::FoundById<Rml::ObserverPtr<Rml::Element>> found;
Core::HudKit::GivenMarkup<Rml::ObserverPtr<Rml::Element>> given;
bool Alive(const Rml::ObserverPtr<Rml::Element>& ref) { return static_cast<bool>(ref); }

void CommandOwner(const std::string& key, Rml::ObserverPtr<Rml::Element> doc) {
	if (key == "hudorders") ordersDocument = doc;
	if (key == "hudbuild") buildDocument = doc;
}

class Listener final: public Rml::EventListener {
public:
	Listener(std::shared_ptr<Bus> b, std::function<void(const Rml::Dictionary&)> f): bus(std::move(b)),
		fn(std::make_shared<std::function<void(const Rml::Dictionary&)>>(std::move(f))) {}
	void ProcessEvent(Rml::Event& event) override {
		if (!bus->live) return;
		bus->queue.emplace_back([run = fn, parameters = event.GetParameters()] { (*run)(parameters); });
	}
	void OnDetach(Rml::Element*) override { delete this; }

private:
	std::shared_ptr<Bus> bus;
	std::shared_ptr<std::function<void(const Rml::Dictionary&)>> fn;
};

class ClassListener final: public Rml::EventListener {
public:
	ClassListener(std::shared_ptr<Bus> b, std::function<void(const std::vector<std::string>&)> f): bus(std::move(b)),
		fn(std::make_shared<std::function<void(const std::vector<std::string>&)>>(std::move(f))) {}
	void ProcessEvent(Rml::Event& event) override {
		if (!bus->live) return;
		std::vector<std::string> classes;
		for (const auto* e = event.GetTargetElement(); e != nullptr && classes.size() < DEPTH; e = e->GetParentNode()) classes.push_back(e->GetClassNames());
		bus->queue.emplace_back([run = fn, classes = std::move(classes)] { (*run)(classes); });
	}
	void OnDetach(Rml::Element*) override { delete this; }

private:
	static constexpr size_t DEPTH = 3;   // DESIGN: the target and two around it
	std::shared_ptr<Bus> bus;
	std::shared_ptr<std::function<void(const std::vector<std::string>&)>> fn;
};

Panel* ThisPanel(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return nullptr;
	auto* ui = RmlGui::GetLuaState();
	if (ui == nullptr || CLuaHandle::GetHandle(L) != CLuaHandle::GetHandle(ui)) return nullptr;
	// the upvalue is a panel's static name: only Panel::PushLua makes these closures
	const auto* name = static_cast<const char*>(lua_touserdata(L, lua_upvalueindex(1)));
	return static_cast<Panel*>(Registry::Get().Find(name));
}

int LStep(lua_State* L) {
	auto* panel = ThisPanel(L);
	return panel == nullptr ? 0 : panel->DoStep(L);
}

int LEvent(lua_State* L) {
	auto* panel = ThisPanel(L);
	return panel == nullptr ? 0 : panel->DoEvent(L);
}

int LRelease(lua_State* L) {
	if (auto* panel = ThisPanel(L)) panel->DoRelease();
	return 0;
}

int LDoors(lua_State* L) {
	const auto* panel = ThisPanel(L);
	return panel == nullptr ? 0 : panel->DoDoors(L);
}

Value ToValue(lua_State* L, int index) {
	switch (lua_type(L, index)) {
		case LUA_TBOOLEAN: return lua_toboolean(L, index) != 0;
		case LUA_TNUMBER: return static_cast<float>(lua_tonumber(L, index));
		case LUA_TSTRING: {
			size_t size = 0;
			const char* text = lua_tolstring(L, index, &size);
			return std::string(text, size);
		}
		default: return std::monostate{};
	}
}

void SendLua(int script, const std::string& message) {
	try {
		const std::vector<std::uint8_t> data(message.begin(), message.end());
		clientNet->Send(CBaseNetProtocol::Get().SendLuaMsg(gu->myPlayerNum, script, 0, data));
	} catch (const netcode::PackPacketException& ex) {
		LOG_L(L_ERROR, "[KT1] HUD message not sent: %s", ex.what());
	}
}

} // namespace

Rml::ElementDocument* Document() {
	auto* context = RmlGui::GetContext(HUD);
	return context == nullptr ? nullptr : context->GetDocument(HUD);
}

Rml::Element* El(const std::string& id) {
	auto* document = Document();
	if (document == nullptr) {
		found.Clear();
		given.Clear();
		return nullptr;
	}
	return found.Find(id,
		[&](const Rml::ObserverPtr<Rml::Element>& ref) -> Rml::Element* {
			auto* e = ref.get();
			return e != nullptr && e->GetOwnerDocument() == document && e->GetId() == id ? e : nullptr;   // one taken out has no document
		},
		[&]() -> Rml::Element* { return document->GetElementById(id); },
		[](Rml::Element* e) { return e->GetObserverPtr(); });
}

void Text(Rml::Element& element, const std::string& rml) {
	const auto written = element.GetInnerRML();
	if (written == rml || given.Same(&element, rml, written, Alive)) return;
	element.SetInnerRML(rml);
	given.Note(&element, element.GetObserverPtr(), rml, element.GetInnerRML(), Alive);
}

void Style(Rml::Element& element, const char* property, const std::string& value) {
	Rml::PropertyDictionary wanted;
	if (Rml::StyleSheetSpecification::ParsePropertyDeclaration(wanted, property, value)) {
		const auto& set = element.GetLocalStyleProperties();
		bool same = true;
		for (const auto& [id, want]: wanted.GetProperties()) {
			const auto now = set.find(id);
			same = same && now != set.end() && now->second == want;
		}
		if (same) return;
	}
	element.SetProperty(property, value);
}

void Attribute(Rml::Element& element, const char* name, const std::string& value) {
	const auto* now = element.GetAttribute(name);
	if (now == nullptr || now->GetType() != Rml::Variant::STRING || now->Get<Rml::String>() != value) element.SetAttribute(name, value);
}

void Text(const std::string& id, const std::string& rml) {
	if (auto* e = El(id)) Text(*e, rml);
}

void Class(const std::string& id, const char* name, bool on) {
	if (auto* e = El(id)) e->SetClass(name, on);
}

void Slide(const std::string& bar, const std::string& arrow, float px) {
	auto* e = El(bar);
	if (e == nullptr) return;
	const bool moved = px != 0.0f;
	if (moved) Style(*e, "overflow", "hidden");
	else e->RemoveProperty("overflow");
	for (int i = 0; i < e->GetNumChildren(); ++i) {
		auto* c = e->GetChild(i);
		if (c == nullptr) continue;
		if (c->GetId() == arrow) {
			Style(*c, "position", "relative");
			Style(*c, "z-index", "1");
		} else if (moved) {
			Style(*c, "position", "relative");
			Style(*c, "left", std::to_string(px) + "px");
		} else {
			c->RemoveProperty("left");
			c->RemoveProperty("position");
		}
	}
}

std::optional<Rect> PanelRect(const std::string& id) {
	auto* e = El(id);
	if (e == nullptr) return std::nullopt;
	for (const Rml::Element* p = e; p != nullptr; p = p->GetParentNode()) {
		if (p->IsClassSet("hidden") || p->IsClassSet("collapsed")) return std::nullopt;
	}
	const float w = e->GetOffsetWidth();
	const float h = e->GetOffsetHeight();
	if (w <= 0.0f || h <= 0.0f) return std::nullopt;
	return Rect{e->GetAbsoluteLeft(), globalRendering->viewSizeY - e->GetAbsoluteTop() - h, w, h};
}

Size ViewSize() { return {static_cast<float>(globalRendering->viewSizeX), static_cast<float>(globalRendering->viewSizeY)}; }

bool OverHud() { return RmlGui::IsMouseInteractingWith(); }
// RmlUi hears no mouse movement while a button is held (MouseHandler::MouseMove), so OverHud keeps the answer of the press
bool HudAtPointer() {
	auto* context = RmlGui::GetContext(HUD);
	if (context == nullptr || mouse == nullptr) return false;
	const auto* e = context->GetElementAtPoint({static_cast<float>(mouse->lastx), static_cast<float>(mouse->lasty)});
	return e != nullptr && e != context->GetRootElement();
}
Rml::Element* Hover() {
	auto* context = RmlGui::GetContext(HUD);
	return context == nullptr ? nullptr : context->GetHoverElement();
}

float DpRatio() {
	auto* context = RmlGui::GetContext(HUD);
	return context == nullptr ? 1.0f : context->GetDensityIndependentPixelRatio();
}

float Now() {
	static const spring_time start = spring_gettime();
	return (spring_gettime() - start).toSecsf();
}

std::string Number(float value, const char* format) {
	char buffer[128];   // DESIGN: Lua's own formatter needs far less for the HUD's widths
	spring_lua_format(value, format, buffer);
	return buffer;
}

void PushValue(lua_State* L, const Value& value) {
	if (const auto* b = std::get_if<bool>(&value)) lua_pushboolean(L, *b);
	else if (const auto* f = std::get_if<float>(&value)) lua_pushnumber(L, *f);
	else if (const auto* s = std::get_if<std::string>(&value)) lua_pushlstring(L, s->data(), s->size());
	else if (const auto* t = std::get_if<std::shared_ptr<Table>>(&value)) {
		lua_createtable(L, 0, static_cast<int>((*t)->fields.size()));
		for (const auto& [key, field]: (*t)->fields) {
			PushValue(L, field);
			lua_setfield(L, -2, key.c_str());
		}
	} else lua_pushnil(L);
}

RuleInfo Panel::PanelInfo(const char* name, const char* replaces) {
	RuleInfo info{name, 1, false, replaces, false};
	info.persist = Core::Registry::Persist::Stateless;
	return info;
}

void Panel::PushLua(lua_State* state) {
	const auto push = [&](const char* name, lua_CFunction fn) {
		lua_pushlightuserdata(state, const_cast<char*>(Info().name));
		lua_pushcclosure(state, fn, 1);
		lua_setfield(state, -2, name);
	};
	push("Step", LStep);
	push("Event", LEvent);
	push("Release", LRelease);
	if (!Doors().doors.empty()) push("Doors", LDoors);
}

// false: the panel is off or there is no document, the Lua draws
// a console line written inside a panel's own call comes back as an event of it: the outer call's state stays
bool Panel::Enter(lua_State* state) {
	if (!Enabled() || SwitchMode() != Mode::On || !lua_istable(state, 1) || !Ready()) return false;
	auto* now = Document();
	if (now == nullptr) return false;
	L = state;
	lua_getfield(state, 1, "hidden");
	hidden = lua_toboolean(state, -1);
	lua_pop(state, 1);
	const bool fresh = document.get() != now;
	if (fresh) {
		document = now->GetObserverPtr();
		bus->queue.clear();
	}
	bus->live = true;
	if (fresh) Attach();
	if (fresh || !owned) {
		owned = true;
		Taken();
		CommandOwner(Key(), document);
	}
	return true;
}

int Panel::DoStep(lua_State* state) {
	auto* outer = L;
	if (!Enter(state)) return 0;
	// a handler queues nothing more: document events come from the input, between two steps
	auto queue = std::exchange(bus->queue, {});
	for (auto& run: queue) run();
	Update(static_cast<float>(lua_tonumber(state, 2)));
	L = outer;
	lua_pushboolean(state, true);
	return 1;
}

int Panel::DoEvent(lua_State* state) {
	auto* outer = L;
	if (!Enter(state)) return 0;
	size_t size = 0;
	const char* name = luaL_checklstring(state, 2, &size);
	const int base = lua_gettop(state);
	const int results = Event(std::string(name, size));
	L = outer;
	lua_pushboolean(state, true);
	lua_insert(state, base + 1);
	return results + 1;
}

std::string Panel::WidgetFile() const {
	const std::string replaces = Info().replaces;   // "LuaUI/Widgets/<file>.lua ..."
	const auto end = replaces.find(".lua");
	const auto slash = replaces.rfind('/', end);
	return replaces.substr(slash + 1, end - slash - 1);
}

int Panel::DoDoors(lua_State* state) const {
	const auto entry = Doors();
	lua_createtable(state, static_cast<int>(entry.doors.size()), 1);
	lua_pushinteger(state, entry.layer);
	lua_setfield(state, -2, "layer");
	lua_pushstring(state, WidgetFile().c_str());
	lua_setfield(state, -2, "file");
	int i = 0;
	for (const auto& door: entry.doors) {
		lua_newtable(state);
		int field = 0;
		const auto add = [&](const char* text) {
			lua_pushstring(state, text);
			lua_rawseti(state, -2, ++field);
		};
		add(door.kind);
		add(door.name);
		add(door.event);
		for (const char* path: door.pass) add(path);
		lua_rawseti(state, -2, ++i);
	}
	return 1;
}

void Panel::DoRelease() {
	if (owned) {
		CommandOwner(Key(), {});
		Released();
	}
	owned = false;
	bus->live = false;
	bus->queue.clear();
	effects.clear();
}

bool Panel::ArgBool(int i) const { return lua_toboolean(L, FIRST + i); }
float Panel::ArgNumber(int i, float def) const {
	return lua_isnumber(L, FIRST + i) ? static_cast<float>(lua_tonumber(L, FIRST + i)) : def;
}
std::string Panel::ArgString(int i) const {
	size_t size = 0;
	const char* text = lua_isstring(L, FIRST + i) ? lua_tolstring(L, FIRST + i, &size) : nullptr;
	return text == nullptr ? std::string() : std::string(text, size);
}
float Panel::Scale() const {
	Core::HudHost::ScaleInputs in;
	in.vsy = ViewSize().height;
	in.uiscale = ProfileNumber("uiscale", 0.0f);
	return Core::HudHost::ChosenScale(in);
}
Value Panel::Arg(int i) const { return ToValue(L, FIRST + i); }
bool Panel::ArgNil(int i) const { return lua_isnoneornil(L, FIRST + i); }

Value Panel::Profile(const char* key) const {
	if (L == nullptr) return std::monostate{};
	lua_getfield(L, 1, "profile");
	Value out;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, key);
		out = ToValue(L, -1);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return out;
}

float Panel::ProfileNumber(const char* key, float def) const {
	const auto value = Profile(key);
	if (const auto* f = std::get_if<float>(&value)) return *f;
	if (const auto* s = std::get_if<std::string>(&value)) {   // tonumber
		char* end = nullptr;
		const float f = std::strtof(s->c_str(), &end);
		if (end != s->c_str() && *end == '\0') return f;
	}
	return def;
}

bool Panel::ProfileIs(const char* key, bool want) const {
	const auto value = Profile(key);
	const auto* b = std::get_if<bool>(&value);
	return b != nullptr && *b == want;
}

std::string Panel::ProfileString(const char* key) const {
	const auto value = Profile(key);
	const auto* s = std::get_if<std::string>(&value);
	return s == nullptr ? std::string() : *s;
}

std::string Panel::ProfileChoice(const char* key) const {
	const auto value = Profile(key);
	if (const auto* b = std::get_if<bool>(&value)) return *b ? "true" : "false";
	if (const auto* f = std::get_if<float>(&value)) return std::to_string(static_cast<int>(*f));
	const auto* s = std::get_if<std::string>(&value);
	return s == nullptr ? std::string() : *s;
}

void Panel::SetProfile(const char* key, const Value& value) {
	if (L == nullptr) return;
	lua_getfield(L, 1, "profile");
	if (lua_istable(L, -1)) {
		PushValue(L, value);
		lua_setfield(L, -2, key);
	}
	lua_pop(L, 1);
}

Value Panel::ProfileField(const char* key, const char* field) const {
	Value out;
	if (L == nullptr) return out;
	lua_getfield(L, 1, "profile");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, key);
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, field);
			out = ToValue(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return out;
}

void Panel::SetProfileField(const char* key, const char* field, const Value& value) {
	if (L == nullptr) return;
	lua_getfield(L, 1, "profile");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, key);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, -3, key);   // the profile, under the new table and its copy
		}
		PushValue(L, value);
		lua_setfield(L, -2, field);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

void Panel::Call(const char* path, std::initializer_list<Value> args) { effects.emplace_back(path, std::vector<Value>(args)); }
void Panel::Call(const char* path, const std::vector<Value>& args) { effects.emplace_back(path, args); }

void Panel::On(const std::string& id, const char* event, std::function<void(const Rml::Dictionary&)> fn) {
	if (auto* e = El(id)) e->AddEventListener(event, new Listener(bus, std::move(fn)), false);
}

void Panel::OnClick(const std::string& id, std::function<void()> fn) {
	On(id, "click", [run = std::move(fn)](const Rml::Dictionary&) { run(); });
}

void Panel::OnDocument(const char* event, std::function<void(const std::vector<std::string>&)> fn) {
	if (auto* now = Document()) now->AddEventListener(event, new ClassListener(bus, std::move(fn)), false);
}

void Panel::Command(const std::string& command) {
	if (guihandler == nullptr || gs->noHelperAIs) return;
	configHandler->EnableWriting(globalConfig.luaWritableConfigFile);
	guihandler->RunCustomCommands({"@@" + command}, false);
	configHandler->EnableWriting(true);
}

void Panel::RulesMsg(const std::string& message) { SendLua(LUA_HANDLE_ORDER_RULES, message); }
void Panel::UiMsg(const std::string& message) { SendLua(LUA_HANDLE_ORDER_UI, message); }

} // namespace KT1::HudKit

bool KT1::HudHandler::OwnsCommandPanel() {
	const auto* orders = HudKit::ordersDocument.get();
	const auto* build = HudKit::buildDocument.get();
	if (orders == nullptr && build == nullptr) return false;
	const auto* current = HudKit::Document();
	return current != nullptr && (current == orders || current == build);
}
