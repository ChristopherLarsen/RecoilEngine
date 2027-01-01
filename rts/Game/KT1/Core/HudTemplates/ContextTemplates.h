/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Port leaves 17-051/052 (the original's context-based templates): one key cycles the templates that fit what the player points at.
// Engine-free. PARITY: the candidate rule and the cycle (own words below); the rings use the selected faction's placement dimensions.

#ifndef KT1_CORE_HUD_TEMPLATES_CONTEXT_H
#define KT1_CORE_HUD_TEMPLATES_CONTEXT_H

#include "Game/KT1/Core/HudTemplates/Templates.h"
#include "Game/KT1/Core/Input/Ringing.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::HudTemplates {

struct CtxPart { Ident::Line unit; int dx = 0, dz = 0; };   // the unit, of whatever race builds it
enum class CtxLayout { Fixed, Storage, StorageAndFabs, Power, Enclosed };   // Enclosed: the Power ring and the four corners
struct CtxTemplate {
	std::string name;
	int order = 0;                                           // PARITY: ascending order is the cycle order
	bool land = false, water = false, mass = false, hydro = false;
	std::vector<Ident::Kind> onUnit;                         // the kinds of unit that trigger it
	std::vector<CtxPart> parts;                              // the first is the template's anchor
	CtxLayout layout = CtxLayout::Fixed;
};

// a building of this tier and role
constexpr Ident::Kind Bld(int tier, Ident::Role role) { return {static_cast<uint8_t>(tier), Ident::Domain::Building, role}; }
constexpr CtxPart At(int tier, Ident::Role role, int dx = 0, int dz = 0) { return {{Bld(tier, role), 1}, dx, dz}; }
// Keep deposit templates separate from additions around existing structures.
inline const std::vector<CtxTemplate>& CtxBuiltIn() {
	using enum Ident::Role;
	static const std::vector<CtxTemplate> all = {
		{"Point defense", 10, true, false, false, false, {}, {At(2, PointDefence)}},
		{"Air defense", 20, true, true, false, false, {}, {At(2, AntiAir)}},
		{"Torpedo defense", 10, false, true, false, false, {}, {At(2, Torpedo)}},
		{"Hydrocarbon", 100, false, false, false, true, {}, {At(1, Hydro)}},
		{"Extractor", 100, false, false, true, false, {}, {At(3, Extractor)}},
		{"Extractor and storages", 102, false, false, true, false, {}, {At(3, Extractor), At(1, MassStorage)}, CtxLayout::Storage},
		{"Extractor, storages and converters", 103, false, false, true, false, {}, {At(3, Extractor), At(1, MassStorage), At(2, Fabricator)}, CtxLayout::StorageAndFabs},
		{"Storages", 100, false, false, false, false, {Bld(1, Extractor), Bld(2, Extractor), Bld(3, Extractor)}, {At(1, MassStorage)}, CtxLayout::Storage},
		{"Storages and converters", 101, false, false, false, false, {Bld(1, Extractor), Bld(2, Extractor), Bld(3, Extractor)}, {At(1, MassStorage), At(2, Fabricator)}, CtxLayout::StorageAndFabs},
		{"Power generators", 100, false, false, false, false, {Bld(2, Artillery), Bld(3, Artillery), Bld(2, MissileLauncher), Bld(1, Radar), Bld(2, Radar), Bld(3, Omni), Bld(3, Optics)}, {At(1, Generator)}, CtxLayout::Power},
		// PARITY (AppendWallsToPointDefense): a T1 point defense gets a ring of eight walls
		{"Walls", 100, false, false, false, false, {Bld(1, PointDefence)}, {At(1, Wall)}, CtxLayout::Enclosed},
		// PARITY (AppendPowerGeneratorsToEnergyStorage): one generator against each side of a T1 energy storage
		{"Power generators", 100, false, false, false, false, {Bld(1, EnergyStorage)}, {At(1, Generator)}, CtxLayout::Storage},
		// PARITY (AppendT3FabricatorWithStorages): storages edge to edge round a T3 fabricator, three a side
		{"Storages", 100, false, false, false, false, {Bld(3, Fabricator)}, {At(1, MassStorage)}, CtxLayout::Power},
		// PARITY (AppendAirGrid): round a T3 air factory, a T3 generator on each side and an air staging pad beyond each corner,
		// at the original's 8-cell (64 elmo) spacing. The pads come first: the first part may fall back a tier, they have none
		{"Air grid", 100, false, false, false, false, {Bld(3, FactoryAir), Bld(3, AnnexAir)}, {
			At(1, AirPad, 64, 64), At(1, AirPad, -64, 64), At(1, AirPad, 64, -64), At(1, AirPad, -64, -64),
			At(3, Generator, 64, 0), At(3, Generator, -64, 0), At(3, Generator, 0, -64), At(3, Generator, 0, 64)}},
		// PARITY (AppendPowerGeneratorsToSalvation): a pinwheel of four T3 and four T1 generators round the rapid-fire
		// artillery (the original's 20-cell artillery; ours shares its kind with the Mavor), the T1 ones first likewise
		{"Power generators", 100, false, false, false, false, {Bld(4, Artillery)}, {
			At(1, Generator, 48, 32), At(1, Generator, -32, 48), At(1, Generator, -48, -32), At(1, Generator, 32, -48),
			At(3, Generator, 72, -8), At(3, Generator, 8, 72), At(3, Generator, -72, 8), At(3, Generator, -8, -72)}},
	};
	return all;
}

// what the player points at (or arms): the unit's family, else the ground
struct CtxContext {
	Ident::Line unit;          // the unit, also for its singleton template; not listed: no unit context
	bool fromCommand = false;  // the unit came from the armed build command: no singleton
	int mass = 0, hydro = 0;   // deposits in reach of the mouse
	bool onLand = true;
	bool operator==(const CtxContext&) const = default;
};

// PARITY: with a unit context only the templates triggered by that unit (its singleton first when it was not an armed command);
// only without one, the ground's: a mass spot, else a hydro spot, else (no spot) land or water; a last try by the land or water alone
inline std::vector<size_t> CtxCandidates(const CtxContext& c, const std::vector<CtxTemplate>& all) {
	std::vector<size_t> out;
	if (c.unit.Listed())
		for (size_t i = 0; i < all.size(); ++i)
			if (std::any_of(all[i].onUnit.begin(), all[i].onUnit.end(), [&](const Ident::Kind& on) { return on == c.unit.kind && (c.unit.variant == 1 || on.role == Ident::Role::Extractor); }) &&
			    !(all[i].layout == CtxLayout::StorageAndFabs && c.unit.kind == Bld(1, Ident::Role::Extractor))) out.push_back(i);
	const bool unitContext = c.unit.Listed() && !out.empty();
	if (!unitContext) {
		const auto by = [&](bool strict) {
			for (size_t i = 0; i < all.size(); ++i) {
				const auto& t = all[i];
				const bool ground = (c.onLand && t.land) || (!c.onLand && t.water);
				const bool hit = strict ? ((c.mass > 0 && t.mass) || (c.mass <= 0 && c.hydro > 0 && t.hydro) || (c.mass <= 0 && c.hydro <= 0 && ground && !t.mass && !t.hydro))
				                        : ground;
				if (hit) out.push_back(i);
			}
		};
		by(true);
		if (out.empty()) by(false);
	}
	std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) { return all[a].order < all[b].order; });
	return out;
}

// the parts as a selection can build them: every part must be buildable; the anchor may fall back to the next lower tier of its family
inline std::optional<std::vector<Part>> CtxResolve(const std::vector<CtxPart>& parts, const std::set<std::string>& can, const IdentOf& identOf) {
	const auto byLine = ByLine(can, identOf);
	std::vector<Part> out;
	for (size_t i = 0; i < parts.size(); ++i) {
		auto line = parts[i].unit;
		auto it = byLine.find(line);
		while (i == 0 && it == byLine.end() && line.kind.tier > 1) {
			--line.kind.tier;
			it = byLine.find(line);
		}
		if (it == byLine.end()) return std::nullopt;
		out.push_back({it->second, parts[i].dx, parts[i].dz, 0, 1});
	}
	return out;
}

// A deposit template builds its centre. A template for an existing structure
// leaves that centre free and uses the structure's actual placement size.
template<class Size>
inline std::vector<Part> CtxExpand(const CtxTemplate& t, const std::vector<Part>& parts, Input::Half centre, Size size) {
	if (t.layout == CtxLayout::Fixed || parts.empty()) return parts;
	std::vector<Part> out;
	size_t first = 0;
	if (t.mass) {
		out.push_back(parts.front());
		centre = size(parts.front().name);
		first = 1;
	}
	if (centre.x <= 0 || centre.z <= 0) return {};
	for (size_t i = first; i < parts.size(); ++i) {
		const auto piece = size(parts[i].name);
		if (piece.x <= 0 || piece.z <= 0) return {};
		const auto ring = t.layout == CtxLayout::Power || t.layout == CtxLayout::Enclosed ? Input::Ring::Perimeter :
			(i == first ? Input::Ring::Sides : Input::Ring::Second);
		for (const auto& [x, z]: Input::RingSpots(ring, centre, piece))
			out.push_back({parts[i].name, Offset(x), Offset(z)});
		if (t.layout == CtxLayout::Enclosed)
			for (const auto& [x, z]: Input::RingSpots(Input::Ring::Corners, centre, piece))
				out.push_back({parts[i].name, Offset(x), Offset(z)});
	}
	return out;
}

// the singleton of a unit the player points at, as a part list of its own
inline CtxTemplate CtxSingleton(const Ident::Line& unit) { return {"Single", -1, false, false, false, false, {}, {{unit, 0, 0}}}; }

// PARITY: the step grows per press and wraps; 1-based position in the cycle
inline int CtxStep(int step, int count) { return count <= 0 ? 0 : step % count; }

} // namespace KT1::Core::HudTemplates

#endif
