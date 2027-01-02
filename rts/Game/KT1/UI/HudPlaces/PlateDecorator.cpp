/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "PlateDecorator.h"

#include "Game/KT1/Core/HudKit/Plate.h"
#include "Game/KT1/Core/HudPlaces/MapFace.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/PropertyDefinition.h>
#include <RmlUi/Core/PropertyDictionary.h>
#include <RmlUi/Core/RenderBox.h>
#include <RmlUi/Core/RenderManager.h>

#include <cmath>

namespace KT1 {
namespace {

using namespace Core::HudKit;
using Core::HudPlaces::MAP_CUT;

constexpr float BAND = 2.0f;             // DESIGN (the mock-up's hull): dp, each band's height

struct Parts { Rml::Colourb top, bottom, light, dark, cover, edge; Rml::NumericValue line, reach, hole, step, stepAt; };

class Plate final: public Rml::Decorator {
public:
	explicit Plate(const Parts& parts): parts(parts) {}

	Rml::DecoratorDataHandle GenerateElementData(Rml::Element* element, Rml::BoxArea area) const override {
		auto* manager = element->GetRenderManager();
		if (manager == nullptr) return INVALID_DECORATORDATAHANDLE;
		const auto box = element->GetRenderBox(area);
		const auto size = box.GetFillSize(), offset = box.GetFillOffset();
		const auto& style = element->GetComputedValues();
		const float opacity = style.opacity();
		const auto colour = [&](const Rml::Colourb& c) {
			constexpr float MOST = 255.0f;   // DESIGN: of a byte
			return Straight(c.red / MOST, c.green / MOST, c.blue / MOST, c.alpha / MOST * opacity);
		};
		// whole pixels, so that every band and the edge look the same all the way
		const auto whole = [](float px) { return px > 0.0f ? std::max(1.0f, std::round(px)) : 0.0f; };
		PlateStyle look{colour(parts.top), colour(parts.bottom), colour(parts.light), colour(parts.dark), colour(parts.cover), colour(parts.edge),
			parts.light.alpha > 0 || parts.dark.alpha > 0 ? whole(BAND * Density(*element)) : 0.0f, whole(element->ResolveLength(parts.line)),
			whole(element->ResolveLength(parts.hole)), MAP_CUT * Density(*element)};
		look.step = std::round(element->ResolveLength(parts.step));
		look.stepAt = std::round(element->ResolveNumericValue(parts.stepAt, size.x));
		const auto cut = box.GetBorderRadius();
		const auto built = BuildPlate(size.x, size.y, {cut[0], cut[1], cut[2], cut[3]}, look, whole(element->ResolveLength(parts.reach)));

		Rml::Mesh mesh;
		mesh.vertices.reserve(built.vertices.size());
		for (const auto& v: built.vertices) {
			const auto byte = [](float part) { return static_cast<Rml::byte>(std::lround(std::clamp(part, 0.0f, 1.0f) * 255.0f)); };   // DESIGN: of a byte
			Rml::Vertex out;
			out.position = Rml::Vector2f(v.x, v.y) + offset;
			out.colour = Rml::ColourbPremultiplied(byte(v.colour.r), byte(v.colour.g), byte(v.colour.b), byte(v.colour.a));
			out.tex_coord = {};
			mesh.vertices.push_back(out);
		}
		mesh.indices = built.indices;
		return reinterpret_cast<Rml::DecoratorDataHandle>(new Rml::Geometry(manager->MakeGeometry(std::move(mesh))));
	}
	void ReleaseElementData(Rml::DecoratorDataHandle data) const override { delete reinterpret_cast<Rml::Geometry*>(data); }
	void RenderElement(Rml::Element* element, Rml::DecoratorDataHandle data) const override {
		reinterpret_cast<Rml::Geometry*>(data)->Render(element->GetAbsoluteOffset(Rml::BoxArea::Border));
	}

private:
	static float Density(Rml::Element& element) { return element.ResolveLength(Rml::NumericValue(1.0f, Rml::Unit::DP)); }

	Parts parts;
};

class Instancer final: public Rml::DecoratorInstancer {
public:
	Instancer() {
		const auto colour = [this](const char* name) { return RegisterProperty(name, "#00000000").AddParser("color").GetId(); };
		const auto length = [this](const char* name) { return RegisterProperty(name, "0px").AddParser("length").GetId(); };
		top = colour("top");
		bottom = colour("bottom");
		light = colour("light");
		dark = colour("dark");
		cover = colour("cover");
		edge = colour("edge");
		line = length("line");
		reach = length("reach");
		hole = length("hole");
		step = length("step");           // see PlateStyle: how far the upper side goes down at step-at, or up (negative)
		stepAt = RegisterProperty("step-at", "0px").AddParser("length_percent").GetId();   // from the left; percent of the width
		RegisterShorthand("decorator", "top, bottom, light, dark, cover, edge, line, reach, hole, step, step-at", Rml::ShorthandType::FallThrough);
	}
	Rml::SharedPtr<Rml::Decorator> InstanceDecorator(const Rml::String&, const Rml::PropertyDictionary& given, const Rml::DecoratorInstancerInterface&) override {
		const auto colour = [&](Rml::PropertyId id) { return given.GetProperty(id)->Get<Rml::Colourb>(); };
		const auto length = [&](Rml::PropertyId id) { return given.GetProperty(id)->GetNumericValue(); };
		return Rml::MakeShared<Plate>(Parts{colour(top), colour(bottom), colour(light), colour(dark), colour(cover), colour(edge), length(line), length(reach), length(hole), length(step), length(stepAt)});
	}

private:
	Rml::PropertyId top, bottom, light, dark, cover, edge, line, reach, hole, step, stepAt;
};

} // namespace

Rml::UniquePtr<Rml::DecoratorInstancer> PlateInstancer() { return Rml::MakeUnique<Instancer>(); }

} // namespace KT1
