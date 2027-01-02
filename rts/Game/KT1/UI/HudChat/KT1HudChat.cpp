/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The chat line, feed and window (code/LuaUI/Widgets/hud_chat.lua; UI-SPEC 5.12). Commands go out as effects, after this panel's
// call: a console line the command writes comes back as an event.

#include <cctype>

#include "Game/ChatMessage.h"
#include "Game/UI/MouseHandler.h"
#include "Game/KT1/Host/MapDrawing.h"
#include "Game/KT1/Host/PingInbox.h"
#include "Game/KT1/Core/HudChat/PublicLine.h"
#include "Game/KT1/Core/HudChat/Chat.h"
#include "Game/KT1/Core/HudChat/Said.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"
#include "Game/KT1/Core/HudAlerts/Alerts.h"
#include "Game/KT1/Core/HudSession/Eject.h"
#include "Game/KT1/Rules/MatchStats/MatchStatsApi.h"
#include "System/Log/ILog.h"
#include "Game/KT1/Host/HudClockbarReads.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Game/KT1/UI/HudHost/Glue.h"
#include "lib/lua/include/LuaInclude.h"
#include "Sim/Misc/GlobalSynced.h"

#include <SDL_keyboard.h>
#include <SDL_mouse.h>

#include <cmath>
#include <deque>
#include <set>

namespace KT1 {
namespace {

namespace C = Core::HudChat;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;

constexpr float GLIDE = 0.3f;                 // DESIGN: seconds of a camera move
constexpr float REDRAW = 1.0f;                // DESIGN: seconds between two feed checks
constexpr float CHARACTER = 0.5f;             // PLACEHOLDER: half an em a character
constexpr int BADGE_ROOM = 4, LEAST_COLUMNS = 20;   // PLACEHOLDER: characters
constexpr int WHEEL_LINES = 3;                      // DESIGN (2026-12-11): lines a wheel notch scrolls
constexpr int KEY_LINES = 10;                       // PARITY: lua.nx2 lua/keymap/keyactions.lua:1870, 1874 (chat_page_up, chat_page_down)
constexpr float NO_WIDTH = 400.0f;            // DESIGN: a feed without a size
constexpr float WINDOW_ALPHA = 0.6f, FEED_ALPHA = 0.35f;   // PLACEHOLDER
constexpr float PLAIN_FONT = 3.0f;            // DESIGN: dp the Bulkhead look adds to the chosen size: 17 for the usual one, as its mock-up
constexpr float PRESS = 0.5f;                 // DESIGN: seconds; a press on the chat button and its click
constexpr int ROW_PADDING = 5;                // DESIGN: dp added to the font's size
constexpr unsigned OBSERVER_RGB[] = {140, 153, 163};   // PLACEHOLDER: the observer square

class HudChat final: public HudKit::Panel {
public:
	HudChat(): Panel(PanelInfo("HudChat", "LuaUI/Widgets/hud_chat.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-30, {   // DESIGN: the widget's layer. KT1 lint: allow frame-literal a layer
			{"lua", "chat", ""},
			{"on", "hidden", "hide"},
			{"action", "chat", "open"},
			{"action", "chatallies", "open", {"=allies"}},
			{"action", "chatpageup", "page", {"=1"}},
			{"action", "chatpagedown", "page", {"=-1"}},
			{"action", "chatlineup", "line", {"=1"}},
			{"action", "chatlinedown", "line", {"=-1"}},
			{"action", "chatcam", "camera"},
			{"callin", "AddConsoleLine", "console"},
			{"callin", "RecvLuaMsg", "message"},
			{"callin", "MouseWheel", "wheel"},
			{"shutdown", "console 1", ""},
			{"api", "hudChat.Open", "openapi"},
			{"api", "hudChat.Close", "close"},
			{"api", "hudChat.Send", "send"},
			{"api", "hudChat.IsOpen", "isopen"},
			{"api", "hudChat.LastLine", "lastline"},
			{"api", "hudChat.Tab", "tab"},
			{"api", "hudChat.SetText", "settext"},
			{"api", "hudChat.Cancel", "cancel"},
			{"api", "hudChat.HintRows", "hintrows"},
			{"api", "hudChat.Marker", "marker"},
			{"api", "hudChat.CamToggle", "camtoggle"},
			{"api", "hudChat.Cols", "cols"},
			{"api", "hudChat.Lines", "lines"},
			{"api", "hudChat.Target", "target"},
		}};
	}
	void Attach() override {
		plain.clear();
		hovers = false;
		// a single-line text field reports Enter as a change with a line break
		On("chat-input", "change", [this](const Rml::Dictionary& d) {
			if (!open) return;
			if (Rml::Get(d, "linebreak", false)) Send(Typed());
			else RefreshHint(Typed());
		});
		On("chat-input", "blur", [this](const Rml::Dictionary&) {
			auto* e = HudKit::El("chat-input");
			if (e == nullptr) return;
			if (refocus) {                        // Tab's default moves the focus: it stays in the field
				refocus = false;
				e->Focus();
			} else if (open && !e->IsPseudoClassSet("focus")) {
				Close();
				// A feed press takes focus on down. Close the field now, but keep the
				// actual row alive for Rml's click on up, including across panel steps.
				feedBlur = true;
			}
		});
		On("chat-input", "keydown", [this](const Rml::Dictionary& d) {
			if (!open) return;
			const int key = Rml::Get(d, "key_identifier", 0);
			if (key == Rml::Input::KI_TAB) {
				refocus = true;
				Tab();
			} else if (key == Rml::Input::KI_PRIOR) Scroll(U::Keys().shift ? 1 : pageRows);   // port 18-005; PARITY: Shift+Page moves one line
			else if (key == Rml::Input::KI_NEXT) Scroll(U::Keys().shift ? -1 : -pageRows);
			else if ((key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN) && (console || hints.empty())) {   // port 27-023 (console, 50 lines); PARITY: sent lines, 32
				auto& h = console ? history : sentHistory;
				const auto line = key == Rml::Input::KI_UP ? h.Older(Typed()) : h.Newer();
				if (line) SetTyped(*line);
			} else if (key == Rml::Input::KI_UP) MoveHint(-1);
			else if (key == Rml::Input::KI_DOWN) MoveHint(1);
		});
		// Ctrl makes the rows take the mouse, for copying. A right click is no use to them: the waypoint behind the row gets it
		for (const auto& [event, door]: {std::pair{"mousedown", "hudQueueEdit.RowPress"}, std::pair{"mouseup", "hudQueueEdit.RowRelease"}})
			On("chatfeed", event, [this, door](const Rml::Dictionary& d) {
				constexpr int RML_RIGHT = 1;   // DESIGN: RmlUi's button number
				if (Rml::Get(d, "button", 0) == RML_RIGHT) HudGlue::CallWg(L, door, 0, 0);
			});
		On("chat-view", "mousedown", [this](const Rml::Dictionary&) {   // port 18-173: whether a line carries my view
			camera = !camera;
			ShowCamera();
			Focus();
		});
		if (Bulkhead()) OnClick("chat-chip", [this] {
			if (HudKit::Now() - closed > PRESS) Open(false, std::nullopt);   // else the press took the caret out of the open line, which closed it
		});
		On("chat-to", "mousedown", [this](const Rml::Dictionary&) {
			if (prompt) return;
			target = C::NextTarget(target, Players(), Observing());
			if (target.kind == C::Target::Kind::Player) target = Recipient(target.name);
			ShowTarget();
			Focus();
		});
	}
	void Taken() override {
		feedBlur = false;
		dirty = true;
		MapDrawing::Mutes(muted);
	}
	void Released() override {                    // the Lua has the lines
		MapDrawing::Mutes({});
		lines.clear();
		open = false;
	}
	void Update(float dt) override {
		RefreshGiftView();
		if (open && observersOnly != (Observing() && !M::Replay())) ShowTarget();
		for (const auto& gift: PingInbox::TakeGifts()) Gifted(gift);
		PortLeavesTest(dt);
		const bool copy = U::Keys().ctrl;
		if (copy != copyMode) {
			copyMode = copy;
			dirty = true;
		}
		const bool plainLook = Bulkhead();
		if (const bool now = plainLook && Hovers(); now != hovers) {
			hovers = now;
			dirty = true;
		}
		if (feedBlur && !hidden && FeedPressed()) return;   // Close left dirty set for the first step after release
		feedBlur = false;
		if (!plainLook) {
			const auto view = HudKit::ViewSize();
			if (view.width != feedView.width || view.height != feedView.height || HudKit::DpRatio() != feedDp) dirty = true;
			if ((copyMode || feedPositioned) && Positioned(HudKit::El("chatfeed")) != feedPositioned) dirty = true;
			if ((Caption() != nullptr) != captionShown) dirty = true;
		}
		since += dt;
		if (!dirty && since < REDRAW) return;
		since = 0.0f;
		dirty = false;
		if (plainLook) RenderPlain();
		else Render();
	}
	int Event(const std::string& name) override {
		RefreshGiftView();
		if (name == "open") Open(ArgString(0) == "allies", std::nullopt);
		else if (name == "page") Turn(ArgString(0) == "1" ? KEY_LINES : -KEY_LINES);
		else if (name == "line") Turn(ArgString(0) == "1" ? 1 : -1);
		else if (name == "openapi") Open(ArgBool(0), std::nullopt);
		else if (name == "prompt") Open(false, ArgString(0));
		else if (name == "close") Close();
		else if (name == "send") Send(ArgString(0));
		else if (name == "cancel") Cancel();
		else if (name == "settext") SetTyped(ArgString(0));
		else if (name == "hide") {
			if (hidden) feedBlur = false;
			if (hidden && open) Close();
			for (const char* id: {"chatfeed", "chat-chip"}) HudKit::Class(id, "hidden", hidden);
		} else if (name == "camera") {            // R7
			camera = !camera;
			ShowCamera();
			Call("Spring.Echo", {std::string("Chat camera view ") + (camera ? "on" : "off")});
		} else if (name == "console") Console(ArgString(0));
		else if (name == "wheel") {               // over the open window the wheel scrolls it, not the camera
			const bool over = (open || hovers) && OverFeed();
			if (over) {
				// A caption can leave Glass with fewer rows than one notch. Keep every row reachable.
				const int step = Bulkhead() ? WHEEL_LINES : std::min(WHEEL_LINES, pageRows);
				Scroll(ArgBool(0) ? step : -step);
			}
			lua_pushboolean(L, over);
			return 1;
		}
		else if (name == "marker") Marker(static_cast<int>(ArgNumber(0)), ArgString(1), ArgNumber(2), ArgNumber(3), ArgNumber(4));   // DESIGN: argument places
		else if (name == "add") AddArgs();
		else return Query(name);
		return 0;
	}

private:
	struct Line {
		int id = 0;
		std::string text, kind, stamp;
		float at = 0.0f;
		C::Link link;
		std::optional<int> team;
		std::optional<std::string> sender;
		bool observer = false, diagnostic = false;
		int senderId = -1;
	};

	static bool OverFeed(const char* part = "chatfeed") {
		const auto r = HudKit::PanelRect(part);
		const auto m = HudUnits::Mouse();
		return r && m.x >= r->x && m.x <= r->x + r->width && m.y >= r->y && m.y <= r->y + r->height;
	}
	bool Hovers() const {                 // the lines show while the mouse is on the button, and stay while it is on them
		if (hidden) return false;
		for (auto* e = HudKit::Hover(); e != nullptr; e = e->GetParentNode()) if (e->GetId() == "chat-chip") return true;
		return hovers && OverFeed("chat-stack");   // with the gap between the two
	}
	void Scroll(int older) {                      // lines back from the newest
		back = std::max(0, back + older);
		dirty = true;
	}

	// PARITY: lua.nx2 lua/ui/game/chat/ChatInterface.lua:485 OpenAndScrollLines: the keys open the window too. With the caret in
	// the field its own keys turn the page.
	void Turn(int older) {
		if (hidden) return;
		if (!open) Open(false, std::nullopt);
		else if (auto* e = HudKit::El("chat-input"); e != nullptr && e->IsPseudoClassSet("focus")) return;
		Scroll(older);
	}

	int Query(const std::string& name) {
		if (name == "message") {
			const bool taken = Message(ArgString(0), static_cast<int>(ArgNumber(1)));
			lua_pushboolean(L, taken);
		} else if (name == "isopen") lua_pushboolean(L, open);
		else if (name == "tab") lua_pushboolean(L, Tab());
		else if (name == "hintrows") lua_pushinteger(L, static_cast<int>(hints.size()));
		else if (name == "camtoggle") {
			if (!ArgNil(0)) camera = ArgBool(0);
			lua_pushboolean(L, camera);
		} else if (name == "cols") HudKit::PushValue(L, columns);
		else if (name == "target") HudKit::PushValue(L, C::TargetLabel(target, Observing() && !M::Replay()));
		else if (name == "click") {               // the line's number, the copy modifier
			const auto* l = Find(static_cast<int>(ArgNumber(0)));
			lua_pushboolean(L, l != nullptr && Click(*l, ArgBool(1)));
		} else if (name == "lastline") {
			if (lines.empty()) return 0;
			HudKit::PushValue(L, lines.back().text);
			HudKit::PushValue(L, LinkTable(lines.back().link));
			return 2;                             // DESIGN: results
		} else if (name == "lines") {
			lua_newtable(L);
			int i = 0;
			for (const auto& l: lines) {
				HudKit::PushValue(L, LineTable(l));
				lua_rawseti(L, -2, ++i);          // DESIGN: the table under the row
			}
		} else return 0;
		return 1;
	}
	static HudKit::Value LinkTable(const C::Link& link) {
		if (link.kind == C::Link::Kind::None) return std::monostate{};
		auto out = std::make_shared<HudKit::Table>();
		const char* kind = link.kind == C::Link::Kind::Point ? "point" : link.kind == C::Link::Kind::Area ? "area" : "view";
		auto fields = std::make_shared<HudKit::Table>();
		if (!link.camera.empty()) fields->fields["name"] = link.camera;
		for (const auto& [key, value]: link.view) fields->fields[key] = value;
		out->fields[kind] = fields;
		return out;
	}
	static HudKit::Value LineTable(const Line& l) {
		auto out = std::make_shared<HudKit::Table>();
		out->fields = {{"id", static_cast<float>(l.id)}, {"text", l.text}, {"kind", l.kind}, {"stamp", l.stamp}, {"link", LinkTable(l.link)}, {"observer", l.observer}};
		if (l.team) out->fields["team"] = static_cast<float>(*l.team);
		if (l.sender) out->fields["sender"] = *l.sender;
		return out;
	}
	const Line* Find(int id) const {
		for (const auto& l: lines) if (l.id == id) return l.kind == "gift" && giftView != GiftView() ? nullptr : &l;
		return nullptr;
	}

	static std::vector<std::string> Players() {
		std::vector<std::string> out;
		for (const auto& p: M::Players()) if (C::Eligible(p.id, M::MyPlayer(), p.active, M::Plays(p.id))) out.push_back(p.name);
		std::sort(out.begin(), out.end());
		return out;
	}
	static std::optional<HudPlayer> Player(const std::string& name) {
		for (auto& p: M::Players()) if (p.name == name) return p;
		return std::nullopt;
	}
	static C::Target Recipient(const std::string& name) {
		C::Target result{C::Target::Kind::Player, name};
		for (const auto& p: M::Players()) {
			if (p.name != name || !C::Eligible(p.id, M::MyPlayer(), p.active, M::Plays(p.id))) continue;
			if (result.id >= 0) return {C::Target::Kind::Player, name}; // ambiguous, keep private but unsendable
			result.id = p.id;
			result.team = p.team;
		}
		return result;
	}
	static bool CanGift(int team) {
		if (team < 0 || team == M::OwnTeam() || M::Spectating() || M::Replay()) return false;
		const auto army = M::Army(team);
		return army && army->mutual && !army->dead && !army->gaia;
	}
	static bool Observing() { return M::Replay() || (M::Spectating() && !M::Plays(M::MyPlayer())); }   // a defeated player with a playing ally still talks as a player

	void Add(const std::string& text, const std::string& kind, C::Link link = {}, std::optional<int> team = {}, std::optional<std::string> sender = {}, bool observer = false, bool diagnostic = false) {
		const int senderId = sender ? Recipient(*sender).id : -1;
		lines.push_back({++lastId, text, kind, Core::HudKit::Clock(static_cast<int>(MatchClockSeconds(static_cast<float>(M::Frame()) / M::FramesPerSecond()))),
			HudKit::Now(), std::move(link), team, std::move(sender), observer, diagnostic, senderId});
		while (lines.size() > C::SCROLLBACK) lines.pop_front();
		dirty = true;
	}
	void System(const std::string& text) { Add(text, "system"); }

	// the still-Lua checks' message: text, kind, team, sender, observer, link kind, its values
	void AddArgs() {
		constexpr int TEAM = 2, SENDER = 3, OBSERVER = 4, LINK = 5, VALUES = 6;   // DESIGN: argument places
		C::Link link;
		const auto kind = ArgString(LINK);
		if (kind == "point" || kind == "area") {
			link.kind = kind == "point" ? C::Link::Kind::Point : C::Link::Kind::Area;
			for (size_t i = 0; i < link.at.size(); ++i) link.at[i] = ArgNumber(VALUES + static_cast<int>(i));
		} else if (kind == "view") {
			link.kind = C::Link::Kind::View;
			link.camera = ArgString(VALUES);
			int i = VALUES;
			for (const char* key: C::VIEW_FIELDS) if (!ArgNil(++i)) link.view[key] = ArgNumber(i);
		}
		Add(ArgString(0), ArgString(1), link, ArgNil(TEAM) ? std::nullopt : std::optional(static_cast<int>(ArgNumber(TEAM))),
			ArgNil(SENDER) ? std::nullopt : std::optional(ArgString(SENDER)), ArgBool(OBSERVER));
	}

	std::string Typed() const {
		auto* e = HudKit::El("chat-input");
		return e == nullptr ? std::string() : e->GetAttribute<Rml::String>("value", "");
	}
	void SetField(const std::string& s) {
		if (auto* e = HudKit::El("chat-input")) e->SetAttribute("value", s);
	}
	void Focus() {
		if (auto* e = HudKit::El("chat-input")) e->Focus();
	}
	void SetTyped(const std::string& s) {
		SetField(s);
		RefreshHint(s);
	}
	void ShowCamera() { HudKit::Text("chat-view", camera ? "View on" : "View off"); }
	void ShowTarget() {   // port 27-023: console mode shows "Console:" and marks the chat line
		observersOnly = Observing() && !M::Replay();
		HudKit::Text("chat-to", console ? "Console:" : Esc(prompt ? *prompt : C::TargetLabel(target, observersOnly)));
		HudKit::Class("chatline", "console", console);
	}

	void Open(bool allies, std::optional<std::string> ask) {
		if (hidden) return;
		feedBlur = false;
		hints.clear();
		cycle.reset();
		hintOff = false;
		hintAt = 0;
		prompt = std::move(ask);
		target = {C::ToAllies(ProfileString("chattarget") == "allies", allies) ? C::Target::Kind::Allies : C::Target::Kind::All};
		open = true;
		back = 0;
		ShowTarget();
		ShowCamera();
		HudKit::Class("chatline", "hidden", false);
		SetField("");
		Focus();
		Call("WG.hudChatData.Focus", {true});
		dirty = true;
	}
	void Close() {
		feedBlur = false;
		open = false;
		closed = HudKit::Now();
		prompt.reset();
		Call("WG.hudChatData.Focus", {false});
		if (auto* e = HudKit::El("chat-input")) {
			e->SetAttribute("value", "");
			e->Blur();
		}
		HudKit::Class("chatline", "hidden", true);
		HudKit::Class("chat-hint", "hidden", true);
		dirty = true;
	}

	bool FeedPressed() const {
		auto* feed = HudKit::El("chatfeed");
		if (feed == nullptr || !feed->IsPseudoClassSet("active")) return false;
		// A new viewport or a switch between a saved and default anchor cancels the hold.
		const auto view = HudKit::ViewSize();
		if (view.width != feedView.width || view.height != feedView.height || HudKit::DpRatio() != feedDp) return false;
		if ((feed->GetLocalProperty("top") != nullptr) != feedPositioned) return false;
		// Rml consumes down before gameplay records it. Check the actual button too:
		// a lost window focus can leave :active behind without a matching Rml up.
		return (mouse != nullptr && mouse->IsButtonEmulated(SDL_BUTTON_LEFT)) ||
			(SDL_GetKeyboardFocus() != nullptr && (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0);
	}

	// UI-355, UI-357: the command hint and Tab
	void DrawHint() {
		std::string rml;
		const int n = static_cast<int>(hints.size());
		const int count = Bulkhead() ? C::HINT_ROWS : glassHints;
		const int first = std::max(0, std::min(hintAt - count + 1, n - count));
		for (int i = first; i < std::min(first + count, n); ++i) {
			const auto& c = hints[i];
			rml += std::string("<div class=\"chathint") + (i == hintAt ? " sel" : "") + "\">/" + Esc(c.name) + " " + Esc(c.args) + ": " + Esc(c.desc) + "</div>";
		}
		HudKit::Text("chat-hint", rml);
		HudKit::Class("chat-hint", "hidden", rml.empty());
	}
	void RefreshHint(const std::string& text) {
		if (!text.starts_with("/")) hintOff = false;
		hints = open && !prompt && !hintOff ? C::Hints(text) : std::vector<C::Command>{};
		hintAt = std::max(0, std::min(hintAt, static_cast<int>(hints.size()) - 1));
		DrawHint();
	}
	bool Tab() {
		const auto text = Typed();
		if (!hints.empty()) {
			SetTyped(std::string("/") + hints[hintAt].name + " ");
			cycle.reset();
			return true;
		}
		auto next = C::Complete(text, Players(), cycle);
		if (!next) {
			Call("WG.sound.UI", {std::string("denied")});   // UI-355: an error sound
			return false;
		}
		cycle = std::move(next);
		SetField(cycle->result);
		return true;
	}
	void MoveHint(int d) {
		const int n = static_cast<int>(hints.size());
		if (n == 0) return;
		hintAt = (hintAt + d + n) % n;
		DrawHint();
	}
	void Cancel() {                               // UI-355 Esc: the hint first, then the text, then the window
		feedBlur = false;
		if (!hints.empty()) {
			hintOff = true;
			RefreshHint(Typed());
		} else if (!Typed().empty() && !prompt) {
			SetTyped("");
			cycle.reset();
		} else Close();
	}

	// UI-GAP-027 v3 R7: with the camera toggle on, a message carries the sender's view
	void SendCamera(const C::Action& action, bool liveObserver) {
		if (!camera) return;
		const auto cam = M::CameraState();
		Call("Spring.SendLuaUIMsg", {C::EncodeView(cam.name, cam.state), C::CameraAudience(action, liveObserver)});
	}
	void Go(const std::string& name, const C::View& view) {
		auto table = std::make_shared<HudKit::Table>();
		if (!name.empty()) table->fields["name"] = name;
		for (const auto& [key, value]: view) table->fields[key] = value;
		Call("WG.hudChatData.SetCamera", {table, GLIDE});
	}
	bool GoTo(const C::Link& link) {
		using K = C::Link::Kind;
		if (link.kind == K::None) return false;
		if (link.kind == K::View) Go(link.camera, link.view);
		else if (link.kind == K::Point) Call("WG.hudChatData.SetTarget", {link.at[0], link.at[1], link.at[2], GLIDE});   // DESIGN: x, y, z
		else {
			const auto cam = M::CameraState();
			const auto v = HudKit::ViewSize();
			Go(cam.name, C::AreaView(link, cam.state, v.width / std::max(v.height, 1.0f)));
		}
		return true;
	}
	bool Click(const Line& l, bool copy) {        // UI-GAP-027 R4
		if (!copy) return GoTo(l.link);
		Call("Spring.SetClipboard", {C::CopyText(l.text, l.sender)});
		System("Copied.");
		return true;
	}

	void Do(const C::Action& a, const C::Target& to) {
		using K = C::Action::Kind;
		const auto command = [this](const std::string& c) { Call("Spring.SendCommands", {c}); };
		switch (a.kind) {
			case K::None: break;
			case K::Say:
			case K::Taunt: {
				const bool liveObserver = Observing() && !M::Replay();
				SendCamera(a, liveObserver);
				for (const auto& part: C::SayCommands(a, liveObserver, ChatMessage::MAX_MSG_SIZE)) command(part);
				break;
			}
			case K::Whisper:
				for (const auto& part: C::WhisperCommands(to.id, a.text, ChatMessage::MAX_MSG_SIZE)) command(part);
				break;
			case K::GiftUnits:
			case K::GiftResources: {
				if (a.kind == K::GiftUnits && a.name.empty()) {
					const auto pointer = U::Mouse();
					const auto unit = U::UnitAt(static_cast<int>(pointer.x), static_cast<int>(pointer.y));
					const int team = unit ? U::TeamOf(*unit) : -1;
					if (team < 0 || team == M::OwnTeam() || !M::Allied(team, M::OwnTeam())) System("Point to an allied unit or give a player name.");
					else Call("WG.hudRelations.AskGiveUnits", {static_cast<float>(team)});
					break;
				}
				const float share = a.share.value_or(C::QUICK_SHARE);
				if (a.kind == K::GiftUnits) Call("WG.hudRelations.AskGiveUnits", {static_cast<float>(to.team)});
				else Call("WG.hudRelations.GiveShares", {static_cast<float>(to.team),
					a.resource == C::Action::Resource::Power ? 0.0f : share,
					a.resource == C::Action::Resource::Material ? 0.0f : share});
				break;
			}
			case K::Mute:
				sent.erase(a.name);
				muted.insert(a.name);
				MapDrawing::Mutes(muted);
				System(a.name + " muted for this match.");
				break;
			case K::Unmute:
				muted.erase(a.name);
				MapDrawing::Mutes(muted);
				System(a.name + " unmuted.");
				break;
			case K::Session: Call("WG.feGame.ChatCommand", {a.text, a.name}); break;
			case K::Recipient:
				target = a.name.empty() ? C::Target{a.allies ? C::Target::Kind::Allies : C::Target::Kind::All} : to;
				ShowTarget();
				SetTyped("");
				Focus();
				break;
			case K::Clear:
				lines.clear();
				dirty = true;
				break;
			case K::Recall: RulesMsg("mch:vote:1"); break;   // REQ: a yes on a team recall vote
			case K::ToEngineers: Call("WG.hudQueueEdit.ToEngineers", {}); break;
			case K::Error: System(a.text); break;
			case K::Help:
				for (const auto& h: C::COMMANDS) System(std::string("/") + h.name + " " + h.args + ": " + h.desc);
				break;
			case K::Console:
				console = !console;
				history.at = -1;
				System(console ? "Console on: lines run as engine commands. /console ends it." : "Console off.");
				ShowTarget();
				break;
			case K::Seek:
				Core::HudSpecbar::PendingSeek() = Core::HudSpecbar::SeekRequest{static_cast<float>(std::atoi(a.text.c_str())) / M::FramesPerSecond(), true};
				break;
			case K::Engine:
				if (console) System("> " + a.text);   // port 27-023: the typed command, echoed
				command(a.text);
				if (!a.name.empty()) command(a.name);
				break;
		}
	}
	void Send(const std::string& text) {
		if (prompt) {
			Close();
			Call("WG.hudChatData.Answer", {Core::HudKit::Trim(text)});
			return;
		}
		const auto a = C::Parse(text, {target, Observing(), Players(), ++roll, console, M::Replay(), M::Frame(), !M::Replay() && M::Players().size() > 1, M::Spectating()});
		C::Target to;
		if (a.Addressed()) {
			to = Recipient(a.name);
			if (Observing() || !C::Deliverable(a, to, !a.Gift() || CanGift(to.team))) {
				System("Cannot send to " + a.name + ". Check the recipient.");
				return; // keep the draft private and out of the sent history
			}
		}
		if (console && a.kind == C::Action::Kind::Engine) history.Push(a.text);   // port 27-023
		else if (!console && !prompt && (a.kind == C::Action::Kind::Say || a.kind == C::Action::Kind::Whisper)) sentHistory.Push(Core::HudKit::Trim(text));   // PARITY: the last 32 sent lines
		Do(a, to);
		using K = C::Action::Kind;
		if (a.kind == K::Help || a.kind == K::Error) {   // its answer stands in the open chat, to be read
			SetTyped("");
			Focus();
		} else if (a.kind != K::Recipient) Close();
	}

	void Marker(int team, const std::string& name, float x, float y, float z) {   // a named marker: its line and link
		const auto army = M::Army(team);
		const auto leader = army && army->leader >= 0 ? M::Player(army->leader) : std::nullopt;
		const auto owner = leader ? leader->name : "Army " + std::to_string(team);
		if (muted.contains(owner) || Observing()) return;   // R9: allies only, never an observer
		Add(C::MarkerLine(owner, name), "ally", C::MarkerView(M::CameraState().name, x, y, z), team, owner);   // R8
	}
	bool Message(const std::string& msg, int player) {
		const auto p = M::Player(player);
		if (auto link = C::Decode(msg)) {          // the sender's view or place for their next line
			if (p && !muted.contains(p->name) && (M::Plays(p->id) || Observing())) sent[p->name] = std::move(*link);
			return true;
		}
		return false;
	}
	// leaves 18-004, 18-009: the engine writes an observer's line as "[name] text", which reads like a log line
	std::string AsPlayerLine(const std::string& msg) const {
		if (!msg.starts_with("[")) return msg;
		for (const auto& p: M::Players()) {
			if (!p.spectator) continue;
			if (const auto line = C::ObserverLine(msg, p.name)) return *line;
		}
		return msg;
	}
	static int GiftView() {
		if (Observing() && M::FullView()) return -2;
		return Observing() && !M::Replay() ? -1 : M::OwnTeam();
	}
	void RefreshGiftView() {
		const int view = GiftView();
		if (view == giftView) return;
		giftView = view;
		if (std::erase_if(lines, [](const Line& l) { return l.kind == "gift"; })) dirty = true;
	}
	void Gifted(const PingInbox::Gift& gift) {
		const int me = M::OwnTeam();
		const auto ally = [me](int team) { return me == team || (me >= 0 && M::Allied(team, me) && M::Allied(me, team)); };
		const bool addressed = std::find(gift.audience.begin(), gift.audience.end(), me) != gift.audience.end();
		if (!C::ReceivesGift(ProfileIs(C::GiftOption(gift.linked), false), Observing(), M::Replay(), M::FullView(), addressed, ally(gift.from), ally(gift.to))) return;
		C::Link link;
		if (gift.linked) link = C::MarkerView(M::CameraState().name, gift.x, HudUnits::Height(gift.x, gift.z), gift.z);
		Add(gift.text, "gift", std::move(link));
	}
	void Console(const std::string& raw) {
		const auto said = AsPlayerLine(raw);
		const auto shown = C::FeedLine(said);
		const auto msg = shown.value_or(said);
		if (!devLog) {                             // only the launch flags are constant for this match
			devLog = false;
			for (const auto& [key, value]: M::ModOptions()) devLog = *devLog || C::LogOption(key, value);
		}
		const bool diagnostic = !shown && (!console || C::IsLog(said));   // console mode shows the engine's answer
		if (diagnostic && !*devLog && !console && !ProfileIs("showlog", true)) return;
		const bool isPublic = C::PublicDelivery::Matches(raw);
		auto [kind, name] = C::Classify(msg, isPublic);
		if (!name.empty() && muted.contains(name)) return;
		if (!name.empty() && ProfileIs("taunts", false) && C::PresetTaunt(msg)) { sent.erase(name); return; }   // port 18-115: preset taunts switched off
		C::Link link;
		// Only the typed inbox can supply an addressed gift. Ignore legacy public echoes (development runs keep the log lines).
		if (kind == "system" && C::Gift(msg)) return;
		std::optional<int> team;
		bool observer = false;
		if (!name.empty()) {
			link = C::TakeLink(sent, name, kind);
			const auto p = Player(name);
			const bool watches = p && !M::Plays(p->id);
			if (watches && !Observing()) return;
			if (p) team = p->team;
			observer = kind == "spec" || watches;
		}
		auto [line, sender] = C::Head(msg, isPublic);        // UI-GAP-027 v3 R2
		Add(line, kind, std::move(link), team, std::move(sender), observer, diagnostic);
	}

	std::string Badge(const Line& l) const {       // UI-GAP-027 R1
		if (!l.team && !l.observer) return "";
		const auto army = l.team ? M::Army(*l.team) : std::nullopt;
		const auto b = C::BadgeFor(army ? army->side : "", l.observer);
		const auto& rgb = b.observer || !army ? OBSERVER_RGB : army->rgb;
		return std::string("<span class=\"chatbadge") + (b.observer ? " observer" : "") + "\" style=\"background-color: " + Core::HudKit::Hex(rgb) + ";\">" + Esc(b.letter) + "</span> ";
	}
	// port 18-173: a click on a sender's name starts a whisper to them
	bool WhisperTo(int id) {
		const auto* l = Find(id);
		if (l == nullptr || !l->sender || Observing()) return false;
		const C::Target reply{C::Target::Kind::Player, *l->sender, l->senderId, l->team.value_or(-1)};
		if (!open) Open(false, std::nullopt);
		target = reply;
		ShowTarget();
		Focus();
		return true;
	}
	float Option(const char* key, float low, float high, float def) const { return std::clamp(ProfileNumber(key, def), low, high); }
	// PARITY (18-002, ChatConfigModel): the player's colour for a message kind ("chatcolor_<kind>", "#rrggbb"); empty:
	// the skin's colour
	std::string KindColour(const std::string& kind) const {
		const std::string v = ProfileString(("chatcolor_" + kind).c_str());
		if (v.size() != 7 || v[0] != '#') return {};
		for (size_t i = 1; i < v.size(); ++i) if (std::isxdigit(static_cast<unsigned char>(v[i])) == 0) return {};
		return " color: " + v + ";";
	}

	bool Passes(const Line& l, bool all) const {   // the player's own choice of lines; all: the log lines too
		return C::ShowLine(l.diagnostic, all, ProfileIs("showlog", true)) && C::Shown(l.link, !ProfileIs("chatlinks", false))
			&& !ProfileIs(("chatshow_" + l.kind).c_str(), false);
	}
	// The Bulkhead look: a button with the number of lines; the newest line beside it for the fade time, the last ones on hover, and
	// the page with the line to write in when open
	void RenderPlain() {
		auto* feed = HudKit::El("chatfeed");
		auto* chip = HudKit::El("chat-chip");
		if (feed == nullptr || chip == nullptr) return;
		HudKit::Text("chat-n", std::to_string(std::count_if(lines.begin(), lines.end(), [this](const Line& l) { return Passes(l, false); })));
		HudKit::Class("chat-chip", "on", open);
		const float dp = HudKit::DpRatio(), now = HudKit::Now(), fade = Option("chatfade", C::FADE_MIN, C::FADE_MAX, C::FADE_DEFAULT);
		const float font = Option("chatfont", C::FONT_MIN, C::FONT_MAX, C::FONT_DEFAULT) + PLAIN_FONT;
		constexpr float WIDTH = 510.0f, GAPS = 10.0f, WRITE = 38.0f;   // DESIGN (the mock-up), dp: a line's words, the room round a line, the line to write in
		const int cols = static_cast<int>(WIDTH / (font * CHARACTER)), rowHeight = static_cast<int>(font) + ROW_PADDING;
		columns = Fmt("%d (width %.1f, dp %.3f)", cols, WIDTH * dp, dp);
		const float top = chip->GetAbsoluteTop() / dp, height = HudKit::ViewSize().height / dp;
		const float taken = open ? WRITE + static_cast<float>(std::min<size_t>(hints.size(), C::HINT_ROWS) * rowHeight) : 0.0f;
		pageRows = C::RoomRows(top, top + chip->GetOffsetHeight() / dp, height, top > height / 2, taken, static_cast<float>(rowHeight) + GAPS,   // DESIGN: the middle
			open ? C::WINDOW_LINES : C::FEED_LINES);
		const bool page = open || hovers;
		if (!page) back = 0;

		struct Shown { const Line* line; C::Said said; };
		std::vector<Shown> window;               // the newest first
		int count = 0;
		for (auto it = lines.rbegin(); it != lines.rend() && count < back + pageRows; ++it) {
			if (!Passes(*it, open)) continue;
			if (!page && now - it->at >= fade) break;
			window.push_back({&*it, C::InParts(it->text, it->sender, cols)});
			count += static_cast<int>(window.back().said.rows.size());
			if (!page) break;                    // one new line
		}
		back = std::min(back, std::max(0, count - pageRows));
		int skip = std::max(0, count - back - pageRows), remaining = pageRows;
		std::string rml;
		std::vector<int> shown;
		for (auto it = window.rbegin(); it != window.rend() && remaining > 0; ++it) {
			const auto& l = *it->line;
			if (skip >= static_cast<int>(it->said.rows.size())) {
				skip -= static_cast<int>(it->said.rows.size());
				continue;
			}
			const bool linked = l.link.kind != C::Link::Kind::None;
			rml += Fmt("<div class=\"cm\"><div class=\"chatmsg %s%s\" id=\"chatln%d\" style=\"font-size: %ddp;%s%s%s\">", l.kind.c_str(), linked ? " link" : "", l.id,
				static_cast<int>(font), page || linked || copyMode ? "" : " pointer-events: none;", KindColour(l.kind).c_str(),
				page ? "" : Fmt(" opacity: %.2f;", C::FeedOpacity(now - l.at, fade)).c_str());
			for (size_t i = 0; i < it->said.rows.size(); ++i) {
				if (skip > 0) { --skip; continue; }
				if (remaining == 0) break;
				--remaining;
				rml += Fmt("<div class=\"chatrow\" style=\"height: %ddp; line-height: %ddp;\">", rowHeight, rowHeight);
				if (i == 0) rml += Heading(l, it->said, linked);
				rml += Esc(it->said.rows[i]) + "</div>";
			}
			rml += "</div></div>";
			shown.push_back(l.id);
		}
		if (hovers && !open) rml += "<div class=\"cm\"><div class=\"chatmsg how\">" + Esc(HudData::T("hud.chat.how")) + "</div></div>";
		feedView = HudKit::ViewSize();             // what FeedPressed compares, in this look too
		feedDp = dp;
		feedPositioned = feed->GetLocalProperty("top") != nullptr;
		if (rml == plain) return;
		plain = rml;
		feed->SetInnerRML(rml);
		Wire(shown);
	}
	std::string Heading(const Line& l, const C::Said& said, bool linked) const {   // who said it to whom
		std::string out;
		if (open) out += "<span class=\"chatstamp\">" + l.stamp + "</span> ";
		if (!said.to.empty()) out += "<span class=\"cm-to\">" + Esc(HudData::T("hud.chat." + said.to)) + "</span> ";
		if (!said.name.empty()) {
			const auto army = l.team && !l.observer ? M::Army(*l.team) : std::nullopt;
			out += Fmt("<span class=\"cm-name\" id=\"chatname%d\"%s>", l.id, army ? (" style=\"color: " + Core::HudKit::Hex(army->rgb) + ";\"").c_str() : "") + Esc(said.name) + "</span> ";
		}
		if (linked) out += Fmt("<span class=\"chatcam\" id=\"chatcam%d\">cam</span> ", l.id);
		return out;
	}
	void Wire(const std::vector<int>& shown) {     // the clicks on a drawn page
		onIcon = onName = 0;
		for (const int id: shown) {
			OnClick("chatname" + std::to_string(id), [this, id] { onName = id; });
			OnClick("chatcam" + std::to_string(id), [this, id] { onIcon = id; });   // R3: the icon always goes to the target
			OnClick("chatln" + std::to_string(id), [this, id] {
				const bool icon = std::exchange(onIcon, 0) == id;
				if (std::exchange(onName, 0) == id && WhisperTo(id)) return;
				if (const auto* l = Find(id)) Click(Line(*l), U::Keys().ctrl && !icon);
			});
		}
	}

	static bool Positioned(Rml::Element* feed) { return feed != nullptr && feed->GetLocalProperty("top") != nullptr; }
	static Rml::Element* Caption() {
		auto* e = HudKit::El("caption");
		return e != nullptr && !e->IsClassSet("hidden") ? e : nullptr;
	}

	void Render() {
		auto* feed = HudKit::El("chatfeed");
		const float now = HudKit::Now();
		const float fade = Option("chatfade", C::FADE_MIN, C::FADE_MAX, C::FADE_DEFAULT);
		const float font = Option("chatfont", C::FONT_MIN, C::FONT_MAX, C::FONT_DEFAULT);
		const float dp = HudKit::DpRatio();
		const float width = feed == nullptr ? NO_WIDTH : feed->GetOffsetWidth();
		const int cols = std::max(LEAST_COLUMNS, static_cast<int>(std::floor(width / (font * dp * CHARACTER))) - BADGE_ROOM);
		columns = Fmt("%d (width %.1f, dp %.3f)", cols, width, dp);
		const bool linksOn = !ProfileIs("chatlinks", false);
		const bool echo = ProfileIs("showlog", true);
		constexpr float LIFT_MAX = 400.0f;         // DESIGN: the largest lift the option offers
		const int rowHeight = static_cast<int>(font + ROW_PADDING);
		const auto view = HudKit::ViewSize();
		auto* caption = Caption();
		captionShown = caption != nullptr;
		const int bottom = captionShown ? static_cast<int>(std::ceil((caption->GetAbsoluteTop() + caption->GetOffsetHeight()) / dp)) : 0;
		const auto [page, hintCount] = C::GlassChatPage(static_cast<int>(view.width / dp), static_cast<int>(view.height / dp), rowHeight,
			static_cast<int>(Option("chatlift", 0.0f, LIFT_MAX, 0.0f)), open, Positioned(feed), bottom);
		pageRows = page.rows;
		if (glassHints != hintCount) {
			glassHints = hintCount;
			if (open && !hints.empty()) DrawHint();
		}
		if (!open) back = 0;
		// Filter before counting. A burst of trace messages must not displace
		// the latest player message or become an invisible click target.
		struct MessageRows { const Line* line; std::vector<C::Row> rows; };
		std::vector<MessageRows> window;
		int count = 0;
		for (auto it = lines.rbegin(); it != lines.rend() && count < back + pageRows; ++it) {
			const auto& l = *it;
			if (!C::ShowLine(l.diagnostic, open, echo) || (!open && now - l.at >= fade) || !C::Shown(l.link, linksOn)) continue;
			if (ProfileIs(("chatshow_" + l.kind).c_str(), false)) continue;
			auto rows = C::Rows(l.text, cols, l.link.kind != C::Link::Kind::None, l.sender);
			count += static_cast<int>(rows.size());
			window.push_back({&l, std::move(rows)});
		}
		back = std::min(back, std::max(0, count - pageRows));
		int skip = std::max(0, count - back - pageRows), remaining = pageRows;
		std::string rml;
		std::vector<int> shown;
		for (auto it = window.rbegin(); it != window.rend() && remaining > 0; ++it) {
			const auto& l = *it->line;
			const bool linked = l.link.kind != C::Link::Kind::None;
			// Passive feed rows cross the battlefield. Only links and names
			// take normal clicks until the player opens chat or holds Ctrl to copy.
			const char* pointer = open || linked || copyMode ? "" : " pointer-events: none;";
			rml += Fmt("<div class=\"chatmsg %s%s\" id=\"chatln%d\" style=\"font-size: %ddp; height: auto;%s%s%s\">", l.kind.c_str(), linked ? " link" : "", l.id, static_cast<int>(font), pointer, KindColour(l.kind).c_str(),
				open ? "" : Fmt(" opacity: %.2f;", C::FeedOpacity(now - l.at, fade)).c_str());
			for (const auto& r: it->rows) {
				if (skip > 0) { --skip; continue; }
				if (remaining == 0) break;
				--remaining;
				rml += Fmt("<div class=\"chatrow\" style=\"height: %ddp;\">", rowHeight);
				if (r.badge && open) rml += "<span class=\"chatstamp\">" + l.stamp + "</span> ";
				if (r.badge) rml += Badge(l);
				if (!r.name.empty()) rml += Fmt("<span id=\"chatname%d\" style=\"pointer-events: auto;\">", l.id) + Esc(r.name) + "</span> ";
				if (r.camera) rml += Fmt("<span class=\"chatcam\" id=\"chatcam%d\">cam</span> ", l.id);
				rml += Esc(r.text) + "</div>";
			}
			rml += "</div>";
			shown.push_back(l.id);
		}
		if (feed == nullptr) return;
		feedView = HudKit::ViewSize();
		feedDp = dp;
		feedPositioned = feed->GetLocalProperty("top") != nullptr;
		feed->SetInnerRML(rml);
		Wire(shown);
		const float alpha = open ? Option("chatopacity", 0.0f, 1.0f, WINDOW_ALPHA) : ProfileIs("chatfeedbg", true) ? FEED_ALPHA : 0.0f;
		constexpr float BYTE = 255.0f;             // DESIGN: byte range
		// 18-002 (ChatConfigModel window position): "chatlift" raises the feed, the hint rows and the line together, in dp
		const std::string lift = Fmt(" margin-bottom: %ddp;", page.lift);
		// The window manager also sets inline position properties on the feed.
		HudKit::Style(*feed, "background-color", Fmt("#0c1014%02x", static_cast<unsigned>(std::floor(alpha * BYTE))));
		HudKit::Style(*feed, "margin-bottom", Fmt("%ddp", page.lift));
		for (const char* part: {"chatline", "chat-hint"}) if (auto* e = HudKit::El(part)) HudKit::Attribute(*e, "style", lift);
	}

	// test only (mod option kt1_portleavestest): one [PL18] line a leaf, for the broker cases pl-18*
	void PortLeavesTest(float dt) {
		if (testDone == 2) return;
		const auto on = [](const char* leaf) { const auto v = HudMatch::ModOption("kt1_portleavestest"); return v == "1" || v == leaf; };
		if (testDone == 0 && !(on("18-115") || on("18-109") || on("18-072") || on("18-002") || on("18-027") || on("27-023"))) { testDone = 2; return; }
		if (gs->frameNum <= 0) return;
		testAge += dt;
		if (testDone == 0) {
			testDone = 1;
			namespace HC = Core::HudChat;
			bool taunts = HC::Taunt("0", 0).kind == HC::Action::Kind::Error && HC::Taunt("5", 0).kind == HC::Action::Kind::Error
				&& HC::Taunt("5", 0).text == "Taunts are numbered 1 to 4.";
			for (int n = 1; n <= 4; ++n) {
				const auto a = HC::Taunt(std::to_string(n), 0);
				taunts = taunts && a.kind == HC::Action::Kind::Taunt && a.text == HC::TAUNTS[n - 1];
			}
			if (on("18-115")) LOG("[PL18] 18-115 taunt numbering %s", taunts ? "ok" : "FAIL");
			Core::HudSession::EjectVotes votes;
			const std::vector<int> voters{1, 2, 3};
			const bool first = votes.Vote(1, 0, voters).counted;
			votes.Forget(0);                                  // the target answered: earlier votes lapse
			const auto t = votes.Vote(2, 0, voters);
			const bool lapse = first && t.yes == 1 && !t.passed && votes.Vote(3, 0, voters).passed;
			if (on("18-109")) LOG("[PL18] 18-109 eject votes lapse %s", lapse ? "ok" : "FAIL");
			const std::string rml = Core::HudAlerts::MessagesRml([](const char*) { return std::string("x"); },
				[](const char* key) { return std::string_view(key) == "unit_cap"; });
			const bool notify = Core::HudAlerts::MESSAGES.size() == 7 && rml.find("id=\"nt-7\"") != std::string::npos
				&& rml.find("id=\"na-1\">Me<") != std::string::npos && rml.find("id=\"na-7\">Allies<") != std::string::npos;
			if (on("18-072")) LOG("[PL18] 18-072 notify messages %s", notify ? "ok" : "FAIL");
			Render();
			const auto* line = HudKit::El("chatline");
			const bool lift = line != nullptr && line->GetAttribute<Rml::String>("style", "").find("margin-bottom:") != Rml::String::npos;
			if (on("18-002")) LOG("[PL18] 18-002 chat lift %s", lift ? "ok" : "FAIL");
			if (on("27-023")) {
				const auto verdict = [](bool ok) { return ok ? "ok" : "FAIL"; };
				const auto con = HC::Parse("/console", {});
				LOG("[PL27] 27-023 console parse %s", verdict(con.kind == HC::Action::Kind::Console));
				HC::Context cctx;
				cctx.console = true;
				const auto plain = HC::Parse("fps 1", cctx);
				LOG("[PL27] 27-023 console line %s", verdict(plain.kind == HC::Action::Kind::Engine));
				HC::History h;
				for (int n = 1; n <= 51; ++n) h.Push("cmd" + std::to_string(n));
				const auto newest = h.Older("");
				const auto next = h.Older("");
				bool hist = h.lines.size() == 50 && newest && *newest == "cmd51" && next && *next == "cmd50" && h.lines.front() == "cmd2";
				LOG("[PL27] 27-023 console history %s", verdict(hist));
			}
		}
		constexpr float STATS_AFTER = 20.0f;   // DESIGN: seconds of samples before the class series is read
		if (testAge < STATS_AFTER) return;
		testDone = 2;
		std::vector<int32_t> series;
		const bool stats = MatchStatsApi::ClassSeries(HudMatch::MyTeam(), series) && !series.empty();
		if (on("18-027")) LOG("[PL18] 18-027 class series %s (%d values)", stats ? "ok" : "FAIL", static_cast<int>(series.size()));
	}
	int testDone = 0;
	float testAge = 0.0f;

	std::deque<Line> lines;
	HudKit::Size feedView{};
	float feedDp = 0.0f;
	bool feedPositioned = false, feedBlur = false;
	int giftView = -1;
	bool captionShown = false;
	int glassHints = C::HINT_ROWS;
	int pageRows = C::WINDOW_LINES;
	int lastId = 0, roll = 0, hintAt = 0, onIcon = 0, onName = 0, back = 0;
	C::Target target;
	bool observersOnly = false;
	C::History history;                            // port 27-023: console lines
	C::History sentHistory{{}, -1, {}, C::SENT_HISTORY};   // PARITY: the last 32 sent chat lines
	bool copyMode = false;
	bool open = false, dirty = true, hintOff = false, refocus = false, camera = true, console = false;
	std::optional<std::string> prompt;             // the label while the line is a name dialog
	std::set<std::string> muted;                   // this match only
	std::map<std::string, C::Link> sent;           // a sender's view for their next line
	std::vector<C::Command> hints;
	std::optional<C::Cycle> cycle;
	std::optional<bool> devLog;
	std::string columns;
	float since = 0.0f;
	bool hovers = false;                           // the Bulkhead look: the mouse is on the button or on the lines it opened
	float closed = 0.0f;                           // when the line to write in closed
	std::string plain;                             // the lines as drawn
};

} // namespace

KT1_REGISTER_SYSTEM(HudChat, 8053, HudChat)

} // namespace KT1
