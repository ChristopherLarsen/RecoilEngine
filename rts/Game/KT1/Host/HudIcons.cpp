/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: see HudIcons.h.

#include "HudIcons.h"

#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/IconLexicon/GenericIcon.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "HudUnitReads.h"

namespace KT1::HudIcons {

float ContactRadius(int unit) { return Core::IconLexicon::ContactPickRadius(Icons::Set(), unit); }
float IconRadius(int unit) { return Core::IconLexicon::DrawnPickRadius(Icons::Set(), unit); }

std::string Lexicon(int def, int px) { return Icons::Running() ? Icons::Markup(def, px, -1, {}) : std::string(); }
std::string Corner(int def, int picture, int level, bool bulkhead) {
	const auto* d = HudUnits::Find(def);
	return d == nullptr ? std::string() : Core::HudBuild::CornerRml(Lexicon(def, Core::HudBuild::CornerSize(picture, level, bulkhead)), level, Core::HudBuild::MenuTier(*d) + 1);
}
std::string OfUnit(int unit, int px) { return Icons::Running() ? Icons::UnitMarkup(unit, px) : std::string(); }
std::string ImagePath(int def) {
	const auto* d = HudUnits::Find(def);
	if (d == nullptr) return {};
	const auto* kept = Icons::EngineIconType(def);   // the definition's own: the engine reads a transparent one while the lexicon draws
	const auto path = d->IconPath(kept);
	return !path.empty() && HudUnits::FileExists(path) ? path : std::string();
}
std::string Image(int def, const std::string& attributes) {
	const auto path = ImagePath(def);
	return !path.empty() ? "<img " + attributes + " src=\"../../" + path + "\"/>" : std::string();
}

} // namespace KT1::HudIcons
