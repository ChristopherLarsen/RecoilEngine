/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: build-grid rectangles and resource deposits (gamedata/deposit_cells.lua and the grid half of
// place_rules.lua; REQ BLD-001 R7, R10, BLD-009 R1). Positions in elmos, float as the Lua. Used by buildsteps (extractor
// creation and orders) and placement. No engine include.
#ifndef KT1_PLACEMENT_DEPOSIT_CELLS_H
#define KT1_PLACEMENT_DEPOSIT_CELLS_H

#include <span>

namespace KT1::Core::Placement {

struct Rect {
	float x1 = 0, z1 = 0, x2 = 0, z2 = 0;
};

struct Half {
	float x = 0, z = 0;
};

// a resource point of the map: nx by nz whole cells centred on (x, z); both 0: the one cell holding the point
struct Deposit {
	float x = 0, z = 0;
	int nx = 0, nz = 0;
};

bool Overlap(const Rect& a, const Rect& b);                      // touching edges do not
bool Inside(const Rect& a, const Rect& b);                       // shared edges allowed
bool Nested(const Rect& site, const Rect& deposit);              // either inside the other
Rect Around(float x, float z, Half half);
Half FootprintHalf(int xsize, int zsize, int facing);            // a kind of xsize by zsize engine squares

// the build position on the grid: fine is a kind in the 8-elmo unit (customParams.supcom_footprint_squares)
void Snap(float x, float z, Half half, float cell, bool fine, float& outX, float& outZ);

// PARITY: the original snaps a structure by its footprint (faf-re sim/STIMap.cpp 3209 to 3217, 3642 to 3652, in
// docs/parity/footprint-audit.md); the skirt hangs round it, so it may end on half squares. The centre on one axis of `squares`
// squares: their low edge on the nearest square line, a tie to the even line. The engine's Pos2BuildPos uses it too
float SnapSquareLine(float v, int squares);
// a kind's build position, equal to the engine's Pos2BuildPos for a fine kind
void SnapKind(float x, float z, int xsize, int zsize, int facing, float cell, bool fine, float& outX, float& outZ);

Rect DepositRect(const Deposit& deposit, float cell);
// A map's deposit as the rules use it: its size written out, and its centre on the centre of a square, where the original's
// deposits are and where an extractor (1 square) and a hydrocarbon plant (3) snap. `squares`: the deposit's own size, one of these.
// PARITY: the original makes a deposit whole squares by the same rounding as a footprint, a tie to the even line, so a mass point on
// an odd square line, as our maps write them, is the square below it (faf-re resource/CSimResources.cpp 18 to 30, 114 to 118) and takes an extractor whose footprint nests with it (220 to 244; sim/STIMap.cpp 3694 to 3706). Any other
// structure's skirt keeps half a square clear round a mass point (CSimResources.cpp 304 to 332): the 16 elmos of DepositRect
inline constexpr int MASS_SQUARES = 1;    // PARITY: an extractor's footprint and a mass marker's size
inline constexpr int HYDRO_SQUARES = 3;   // PARITY: a hydrocarbon plant's footprint and its marker's size
Deposit OnSquareCentre(const Deposit& deposit, float cell, int squares);
// the first deposit (list order) nested with the footprint rectangle; -1: none
int Find(std::span<const Deposit> deposits, const Rect& rect, float cell);
// EC2: any overlap of another structure's skirt with a deposit grown on each side by half its own size (`squares`) refuses the site;
// touching edges do not. PARITY: 0.5 for mass, 1.5 for hydrocarbon (faf-re resource/CSimResources.cpp 304 to 331; sim/STIMap.cpp 3712 to 3720)
bool SkirtOver(std::span<const Deposit> deposits, const Rect& skirt, float cell, int squares);
// the deposit whose rectangle holds (x, z), within `slack` elmos; the nearer centre wins, then list order; -1: none
int OnCell(std::span<const Deposit> deposits, float x, float z, float cell, float slack = 0);

} // namespace KT1::Core::Placement

#endif
