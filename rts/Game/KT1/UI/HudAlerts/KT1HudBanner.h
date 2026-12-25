/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The HUD's side of the title banner (Core/HudBanner): the sim's handovers and diplomacy it announces, and the element
// "banner" it places and fills every frame. Held by the HudAlerts panel; its calls belong inside that panel's Update
// and Event.

#ifndef KT1_UI_HUD_ALERTS_BANNER_H
#define KT1_UI_HUD_ALERTS_BANNER_H

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/HudAlerts/Alerts.h"
#include "Game/KT1/Core/HudBanner/Messages.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "System/Log/ILog.h"

namespace KT1 {

class HudTitleBanner {
public:
	// row: an alert row (kind, category, text), for a game package without the banner's element
	using Row = std::function<void(const std::string&, const std::string&, const std::string&)>;
	explicit HudTitleBanner(Row row): row(std::move(row)) {}

	static bool Present() { return HudKit::El("banner") != nullptr; }

	void Listen() {
		DisplaySink::Listen<Core::Relations::ArmyHanded>([this](const Core::Relations::ArmyHanded& m) { handed.push_back(m); });
		DisplaySink::Listen<Core::Relations::Diplomacy>([this](const Core::Relations::Diplomacy& m) { diplomacy.push_back(m); });
	}
	void Show(const std::string& kind, const std::string& category, const Core::HudBanner::Request& request) {
		if (!Present()) {
			row(kind, category, request.text.empty() ? request.title : request.title + ": " + request.text);
			return;
		}
		const auto* card = HudKit::El("gameover");
		if (banner.Show(request, card != nullptr && !card->IsClassSet("hidden"), HudKit::Now()))
			LOG("[Banner] %s", request.title.c_str());
	}
	void Update(const Core::HudAlerts::Focus& focus, bool hidden) {
		Told(focus);
		Draw(hidden);
	}

private:
	// the sim's handovers and diplomacy since the last frame (UI-SCAN PNG-036, 038)
	void Told(const Core::HudAlerts::Focus& focus) {
		const auto name = [](int team) {
			const auto army = HudMatch::Army(team);
			return army ? army->name : std::string("Another army");
		};
		for (const auto& e: handed)
			if (focus.Watches(e.to)) Show("handover", "match", Core::HudBanner::Handed(e, name(e.from)));
		handed.clear();
		for (const auto& e: diplomacy)
			if (const auto request = Core::HudBanner::Diplomacy(e, focus.observer ? -1 : focus.team, name(e.from), name(e.to)))
				Show("diplomacy", "match", *request);
		diplomacy.clear();
	}
	void Draw(bool hidden) {
		namespace B = Core::HudBanner;
		auto* e = HudKit::El("banner");
		if (e == nullptr) return;
		const auto frame = banner.At(HudKit::Now());
		e->SetClass("hidden", hidden || !frame);   // hidden with the UI; its time runs on
		if (!frame) return;
		const auto* request = banner.Current();
		if (written != banner.Shown() || e->GetNumChildren() == 0) {
			written = banner.Shown();
			e->SetInnerRML(B::Markup(*request));
		}
		const float dp = HudKit::DpRatio();
		const auto view = HudKit::ViewSize();
		const float width = 560.0f * dp, height = (request->text.empty() ? 52.0f : 104.0f) * dp;   // DESIGN: the banner's size
		const B::Box place{(view.width - width) * 0.5f, std::max(0.0f, view.height * 0.5f - B::ABOVE_CENTRE * dp - height * 0.5f), width, height};
		B::Box from{view.width * 0.49f, 0.0f, view.width * 0.02f, 0.0f};   // PARITY: announcement.lua:35-45, no control: the top centre
		if (auto* goal = request->goal.empty() ? nullptr : HudKit::El(request->goal);
			goal != nullptr && goal->GetOffsetWidth() > 0.0f && goal->IsVisible(true))
			from = {goal->GetAbsoluteLeft(), goal->GetAbsoluteTop(), goal->GetOffsetWidth(), goal->GetOffsetHeight()};
		const auto box = B::Between(from, place, frame->back);
		const auto px = [](float v) { return HudKit::Number(v, "%.1f") + "px"; };
		HudKit::Style(*e, "left", px(box.x));
		HudKit::Style(*e, "top", px(box.y));
		HudKit::Style(*e, "width", px(box.width));
		HudKit::Style(*e, "height", px(box.height));
		HudKit::Style(*e, "opacity", HudKit::Number(frame->back, "%.3f"));
		if (auto* words = HudKit::El("bn-words")) HudKit::Style(*words, "opacity", HudKit::Number(frame->words, "%.3f"));
	}

	Row row;
	Core::HudBanner::Banner banner;
	int written = 0;
	std::vector<Core::Relations::ArmyHanded> handed;
	std::vector<Core::Relations::Diplomacy> diplomacy;
};

} // namespace KT1

#endif
