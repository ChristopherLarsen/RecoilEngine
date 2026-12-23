/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 19-049 generic fallback icons, 19-052 icon state overlays, 19-053 icons at distance.

#include "../KT1Test.h"
#include "Game/KT1/Core/IconLexicon/GenericIcon.h"
#include "Game/KT1/Core/IconLexicon/IconForce.h"
#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Draw/StrategicIcons/IconShader.h"

#include <string>

using namespace KT1::Core::IconLexicon;

KT1_CASE("ICONGEN-SHAPES", "19-049: each layer has its own generic shape; land and air keep the old ones") {
	KT1_CHECK(GenericShape(GenericLayerOf(true, ContactLayer::Air)) == Shape::Square);
	KT1_CHECK(GenericShape(GenericLayerOf(false, ContactLayer::Land)) == Shape::Diamond);
	KT1_CHECK(GenericShape(GenericLayerOf(false, ContactLayer::Air)) == Shape::Triangle);
	KT1_CHECK(GenericShape(GenericLayerOf(false, ContactLayer::Naval)) == Shape::Rect);
	KT1_CHECK(GenericShape(GenericLayerOf(false, ContactLayer::Sub)) == Shape::Circle);
}

KT1_CASE("ICONGEN-CONTACT-STRUCTURE", "DS-000101: an unidentified structure on radar is a grey square, on land and on water") {
	const IconConfig config;
	const IconParams params;
	const Paint paint;
	IconUnitFacts unit;
	unit.immobile = true;
	for (const float ground: {0.0f, -30.0f}) {
		unit.pos[1] = 1.0f;
		unit.groundHeight = ground;
		IconInstance structure, plain;
		KT1_CHECK(MakeInstance(config, params, nullptr, unit, paint, IconKind::Contact, structure));
		KT1_CHECK_EQ(structure.shape, static_cast<float>(Shape::Square));
		unit.immobile = false;
		KT1_CHECK(MakeInstance(config, params, nullptr, unit, paint, IconKind::Contact, plain));
		KT1_CHECK(plain.shape != static_cast<float>(Shape::Square));
		unit.immobile = true;
	}
}

KT1_CASE("ICONGEN-CONTACT", "19-049: an unidentified contact is drawn grey in the shape of its layer") {
	const IconConfig config;
	const IconParams params;
	IconUnitFacts unit;
	const Paint paint;
	const struct { float height, ground; Shape shape; } rows[] = {
		{10.0f, 0.0f, Shape::Diamond}, {200.0f, 0.0f, Shape::Triangle}, {1.0f, -30.0f, Shape::Rect}, {-40.0f, -80.0f, Shape::Circle}};
	for (const auto& r: rows) {
		unit.pos[1] = r.height;
		unit.groundHeight = r.ground;
		IconInstance out;
		KT1_CHECK(MakeInstance(config, params, nullptr, unit, paint, IconKind::Contact, out));
		KT1_CHECK_EQ(out.shape, static_cast<float>(r.shape));
		KT1_CHECK_EQ(out.colour[0], config.style.contact_grey[0]);
		IconClass hidden;
		hidden.shape = Shape::Bomber;
		KT1_CHECK(MakeInstance(config, params, &hidden, unit, paint, IconKind::Contact, out));
		KT1_CHECK_EQ(out.shape, static_cast<float>(r.shape));
	}
}

KT1_CASE("ICON-RIM-HOVERED", "UI-424: selected and hovered together, both parts of the rim take the body colour; selected alone it is white") {
	const std::string fs = KT1::Icons::ICON_FS;
	const auto count = [&fs](const std::string& what) {
		int n = 0;
		for (size_t at = fs.find(what); at != std::string::npos; at = fs.find(what, at + 1)) ++n;
		return n;
	};
	KT1_CHECK_EQ(count("vec3 ring = hovered ? rgb : vec3(1.0);"), 1);
	KT1_CHECK_EQ(count("vec3 edge = (hovered || selected) ? rgb : vec3(0.0);"), 1);   // selected: no black line under the rim
	KT1_CHECK_EQ(count("col = vec4(ring, 1.0);"), 2);   // round the shape and round the tier marks
	KT1_CHECK_EQ(count("col = vec4(1.0);"), 1);   // the tier marks alone: white in the original (CAM-003 R7; its shader tints only the grey body)
	KT1_CHECK(fs.find("vec3 rgb = vcol.rgb;") < fs.find("vec3 ring ="));
}

KT1_CASE("ICONOVL-FLAGS", "19-052: selected, hovered, paused and stunned set their own bits; an enemy's pause shows nothing") {
	const IconConfig config;
	IconParams params;
	params.force = true;
	IconClass cls = ClassFor(IconDefFacts{}, config);
	const Paint paint;
	IconUnitFacts unit;
	unit.id = 5;
	unit.relation = Relation::Self;
	unit.inLos = true;
	IconInstance out;
	KT1_CHECK(MakeInstance(config, params, &cls, unit, paint, IconKind::Full, out));
	KT1_CHECK_EQ(out.flags, 0.0f);
	unit.selected = unit.paused = unit.stunned = true;
	params.hovered = 5;
	KT1_CHECK(MakeInstance(config, params, &cls, unit, paint, IconKind::Full, out));
	const int all = SHADE_SELECTED | SHADE_HOVERED | SHADE_PAUSED | SHADE_STUNNED;
	KT1_CHECK_EQ(static_cast<int>(out.flags) & all, all);
	unit.relation = Relation::Enemy;
	KT1_CHECK(MakeInstance(config, params, &cls, unit, paint, IconKind::Full, out));
	KT1_CHECK_EQ(static_cast<int>(out.flags) & SHADE_PAUSED, 0);
}

KT1_CASE("ICONOVL-BADGE", "19-052: below the switch a paused own unit shows its badge alone, a stunned one nothing") {
	const IconConfig config;
	IconParams params;
	params.zoom = 0.0f;
	IconClass cls = ClassFor(IconDefFacts{}, config);
	cls.switchZoom = 100.0f;
	IconUnitFacts unit;
	unit.relation = Relation::Self;
	unit.inLos = true;
	unit.stunned = true;
	KT1_CHECK(KindOf(&cls, unit, params) == IconKind::None);
	unit.paused = true;
	KT1_CHECK(KindOf(&cls, unit, params) == IconKind::Badge);
	IconInstance out;
	KT1_CHECK(MakeInstance(config, params, &cls, unit, Paint{}, IconKind::Badge, out));
	KT1_CHECK_EQ(static_cast<int>(out.flags), SHADE_NO_BASE | SHADE_PAUSED);
}

KT1_CASE("ICONFORCE-ALWAYS", "19-053: below the switch zoom no icon; the always option or the far view forces icons; the toggle flips it") {
	const IconConfig config;
	IconParams params;
	params.zoom = 10.0f;
	IconClass cls = ClassFor(IconDefFacts{}, config);
	cls.switchZoom = 500.0f;
	IconUnitFacts unit;
	unit.relation = Relation::Self;
	unit.inLos = true;
	KT1_CHECK(KindOf(&cls, unit, params) == IconKind::None);
	HudOptions options;
	KT1_CHECK(!IconsForced(options, false));
	KT1_CHECK(IconsForced(options, true));
	ToggleAlwaysIcons(options);
	KT1_CHECK(IconsForced(options, false));
	KT1_CHECK_EQ(options.changes, 1u);
	params.force = IconsForced(options, false);
	KT1_CHECK(KindOf(&cls, unit, params) == IconKind::Full);
	ToggleAlwaysIcons(options);
	KT1_CHECK(!IconsForced(options, false) && options.changes == 2u);
	params.iconsOff = true;
	params.force = true;
	KT1_CHECK(KindOf(&cls, unit, params) == IconKind::None);
}
