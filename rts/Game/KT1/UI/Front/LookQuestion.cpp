/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The one question of the menu (owner 2026-12-31): which of the two looks of the interface, with a picture of each. Closing it without
// an answer keeps the look the player has; it is not asked again. Only with the mod option of a player's own start (HudLook.h).

#include "FrontScreens.h"

#include "Game/KT1/Core/HudHost/HudLook.h"
#include "Game/KT1/Host/HudMatchReads.h"

#include <algorithm>
#include <cmath>

namespace KT1::Front {
namespace {

namespace H = Core::HudHost;

struct Choice { const char* look; const char* name; const char* text; };
constexpr Choice CHOICES[] = {{"glass", "look.glass", "look.glass_text"}, {"bulkhead", "look.bulkhead", "look.bulkhead_text"}};

// DESIGN: the dialog's sizes in dp; the pictures are 16:9 and shrink until both stand side by side in the window
constexpr float WIDEST = 560.0f, NARROWEST = 200.0f, BESIDE = 84.0f, BELOW = 290.0f, SHAPE = 16.0f / 9.0f;
constexpr float PART = 0.94f, CARD = 28.0f;   // DESIGN: the share of the window; a card's frame and gap with half the dialog's padding

float PictureWidth(const Host& host) {
	auto* doc = host.Document();
	auto* context = doc == nullptr ? nullptr : doc->GetContext();
	if (context == nullptr) return NARROWEST;
	const float ratio = std::max(0.1f, context->GetDensityIndependentPixelRatio());   // DESIGN: never by zero
	const auto room = context->GetDimensions();
	const float wide = (room.x / ratio * PART - BESIDE) / 2.0f, high = (room.y / ratio - BELOW) * SHAPE;   // DESIGN: two pictures
	return std::floor(std::clamp(std::min(wide, high), NARROWEST, WIDEST));
}
std::string Dp(float n) { return std::to_string(static_cast<int>(n)) + "dp"; }

} // namespace

bool AskLook(Host& host, Fn after) {
	if (host.DialogOpen() || !H::AskLook(HudMatch::ModOption(H::ASK_OPTION), host.Recall(H::ASKED_KEY).Truthy())) return false;
	const auto now = H::LookOf(host.Recall(H::LOOK_KEY).Text());
	const float wide = PictureWidth(host);
	Dialog d;
	d.title = T("look.title");
	d.text = T("look.text");
	d.html = "<div class=\"lk-row\" style=\"height: " + Dp(wide / SHAPE + 86.0f) + ";\">";   // DESIGN: the picture, the name and two lines of text
	for (const auto& c: CHOICES) {
		const bool current = H::LookOf(c.look) == now;
		const auto id = std::string("lk-") + c.look, file = std::string("LuaUI/frontend/look/") + c.look + ".png";
		d.html += "<div class=\"lk-card" + std::string(current ? " current" : "") + "\" id=\"" + id + "\" style=\"width: " + Dp(wide) + ";\">"
			+ "<div class=\"lk-pic\" style=\"height: " + Dp(wide / SHAPE) + ";\">"
			+ (Facts::Exists(file) ? "<img src=\"look/" + std::string(c.look) + ".png\" style=\"width: " + Dp(wide) + "; height: " + Dp(wide / SHAPE) + ";\"/>" : std::string())
			+ "</div><div class=\"lk-name\">" + TE(c.name) + (current ? " <span class=\"lk-now\">" + TE("look.now") + "</span>" : std::string())
			+ "</div><div class=\"lk-text\">" + TE(c.text) + "</div></div>";
		host.box.On(id, [&host, c] {
			const Value look{std::string(c.look)};
			host.Ask("option", {Value(std::string(H::LOOK_KEY)), look});
			host.profile.Set(Value(std::string(H::LOOK_KEY)), look);
			host.Class(host.ids.body, "bulkhead", H::LookOf(c.look) == H::Look::Bulkhead);
			host.Echo(std::string("look question: ") + c.look);
			host.Close();
		});
	}
	d.html += "</div>";
	d.buttons.push_back({.label = T("look.keep"), .cancel = true, .fn = {}, .before = {}});
	d.onClose = [&host, after = std::move(after)] {
		for (const char* name: {"width", "margin-left", "top"}) if (auto* e = host.El(host.ids.dialog)) e->RemoveProperty(name);
		host.Remember(H::ASKED_KEY, Value(true));
		host.Echo("look question closed");
		if (after) after();
	};
	host.Open(std::move(d));
	const float all = 2.0f * (wide + CARD);   // DESIGN: two cards
	if (auto* e = host.El(host.ids.dialog)) {
		e->SetProperty("width", Dp(all));
		e->SetProperty("margin-left", Dp(-all / 2.0f));   // DESIGN: to the middle; the width holds the padding
		e->SetProperty("top", "4%");
		// the height follows from the lines of text, so it is known after the layout only; higher than the window: it stays at the top
		host.Document()->UpdateDocument();
		const float room = static_cast<float>(host.Document()->GetContext()->GetDimensions().y);
		e->SetProperty("top", std::to_string(static_cast<int>(std::max(0.0f, (room - e->GetOffsetHeight()) / 2.0f))) + "px");   // DESIGN: the middle
	}
	host.Echo("look question opened");
	return true;
}

} // namespace KT1::Front
