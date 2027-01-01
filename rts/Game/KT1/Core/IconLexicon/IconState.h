/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the icon instance set and its rules (LUA-FREE H01, UNITDRAW §4.3-4.4; replaces the strategic pass of
// icon_lex). No engine include. The adapter fills IconUnitFacts for the units an event named (and for all of them on a
// rebuild), Core decides what each looks like and keeps the instances; both draws read the same set.
//
// Draw order (PARITY icons I-4): five runs, later on top: ground, air, priority (a def priority below the split),
// selected, the hovered unit; inside a run creation order, ties by id. `order` and `instances` run in that order. The
// set changes on unit create, destroy, sight and radar change, selection, hover, cloak, options and a switch band,
// never per frame, except radar contacts (their position moves every frame).
// Check column "instances": position, class, colour and state bits, by ascending unit id.

#ifndef KT1_CORE_ICON_STATE_H
#define KT1_CORE_ICON_STATE_H

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Common/Column.h"
#include "Game/KT1/Core/Common/DenseIndex.h"
#include "Game/KT1/Core/DrawHost/InstanceStore.h"
#include "HudOptions.h"
#include "IconClass.h"

namespace KT1::Core::IconLexicon {

enum class Relation : uint8_t { Self, Ally, Enemy, Neutral };
enum class IconKind : uint8_t { None, Full, Contact };
enum class ContactLayer : uint8_t { Land, Air, Naval, Sub };

struct Rgb {
	float r = 0.0f, g = 0.0f, b = 0.0f;
};

// DS-000076: a spectator who follows one side sees with that side's sight, so only the full view turns contacts off
constexpr bool ReadsAll([[maybe_unused]] bool spectating, bool fullView) { return fullView; }

// what the adapter reads of one unit
struct IconUnitFacts {
	int32_t id = -1;
	int32_t defId = 0;                 // an index into the classes; below 0: the type is not known
	int32_t team = 0;
	int32_t unitSlot = 0;              // its per-object uniform index
	Relation relation = Relation::Enemy;
	bool fullView = false;             // the local view reads every unit (ReadsAll): no contacts, no ghosts
	bool inLos = false, inRadar = false;
	bool immobile = false;             // a structure, known even of an unidentified contact (its generic shape)
	bool seenBefore = false;           // sight once had (the previous-LOS bit): a structure keeps a ghost icon
	bool selected = false;
	bool cloaked = false;
	bool inView = false;               // in the camera's view (needed below the switch)
	float health = 0.0f, maxHealth = 0.0f;
	float pos[3] = {0.0f, 0.0f, 0.0f}; // as the viewer sees it (a radar contact's carries the radar error)
	float groundHeight = 0.0f;         // under pos (contacts)
	// badges (HUD markup)
	bool building = false, idle = false, fuelLow = false;
	int veterancy = 0;
	// PARITY (icons I-7, I-8)
	bool beingBuilt = false;           // under construction: no icon at any zoom
	bool carried = false;              // aboard in a way that hides it (HiddenAboard): no icon
	bool dead = false;                 // killed, its death still running: no icon from that moment
	bool outside = false;              // beyond the playable area (read of the viewer's own units): no icon
	bool remembered = false;           // a structure destroyed out of sight, drawn where it was last seen
	bool stunned = false;              // the stun badge
	uint8_t underlay = 0;              // script-set strategic underlay kind (UnderlayKindFor); 0: none
};

struct IconParams {
	float scale = 1.0f;                // NearestStep of the option
	bool alt = false;
	float zoom = 0.0f;                 // the view's zoom width x the detail scale, map units (PARITY icons I-1)
	float clampZoom = 0.0f;            // switch_clamp x the widest view's zoom width (no detail scale); 0: none
	bool force = false;                // every unit is an icon (the far view, the always-show option)
	bool iconsOff = false;             // icons switched off: badges alone
	int32_t hovered = -1;
};

// the zoom from which a class is an icon, and whether the view is past it (PARITY icons I-2)
float SwitchZoom(const IconClass& cls, const IconParams& params);
bool PastSwitch(const IconClass* cls, const IconParams& params);
Run RunOf(const IconClass* cls, const IconUnitFacts& unit, const IconParams& params, const IconConfig& config, IconKind kind);

// section 8 colours: the fill of a team in a context, and whether it is the inverted enemy
struct Paint {
	Rgb colour;
	bool inverted = false;
};
Rgb FillColour(const Rgb& team, const IconStyleConfig& style);   // darkened until white lines keep their contrast
Paint PaintFor(const IconConfig& config, RelationMode mode, bool minimap, Relation relation, const Rgb& teamFill);

// PARITY (bug 18): who loses the icon aboard another unit. The viewer's side: an aircraft in a carrier, not one on a landing
// pad nor the load of a transport. The enemy: any aircraft.
bool HiddenAboard(bool air, bool ownSide, bool holderMoves);

// what a unit shows: past the switch every unit the viewer may see; below it radar-only enemies (not ghosts) alone;
// a known fake never, a hidden one as any contact
IconKind KindOf(const IconClass* cls, const IconUnitFacts& unit, const IconParams& params);
uint8_t UnderlayKindFor(std::string_view name);   // exact objective underlay names to kinds 1/2/3; else 0
ContactLayer LayerOf(float height, float groundHeight, const IconViewConfig& view);

// the instance of a unit that shows an icon; false: hidden (a wall below the size limit). cls may be null for a contact
// of unknown type.
bool MakeInstance(const IconConfig& config, const IconParams& params, const IconClass* cls, const IconUnitFacts& unit,
                  const Paint& paint, IconKind kind, IconInstance& out);

// the box of a drawn icon on screen, view px, y up
struct IconRect {
	int32_t unit = -1;
	float x = 0.0f, y = 0.0f;          // centre
	float w = 0.0f, h = 0.0f;
};

// the pixels an icon fills as the shader draws it, about a unit's point on screen: the body and its border, the tier marks below, the
// white ring while selected. The box of IconInstance (width, height) has the ring's room on every side, also unselected
IconRect DrawnBox(const IconConfig& config, const IconInstance& icon, float x, float y);
constexpr float FRAME_PX = 2.0f;   // DESIGN: the line of the frame round the icon under the pointer, whole px
// that frame's outer edge: the line lies outside the icon, a border's width clear of it, at every icon size
IconRect FrameRound(const IconConfig& config, const IconInstance& icon, float x, float y);

int32_t HitRect(std::span<const IconRect> rects, float x, float y);   // the topmost (last) box holding the point, -1
bool IsDoubleClick(float seconds, float dx, float dy, bool sameDef, float gap, float px);

struct IconState {
	DenseIndex units;
	Column<uint32_t> born;             // creation or first-sight counter; 0: not yet
	Column<int32_t> defId, team;
	Column<uint16_t> bits;             // ICON_ bits
	Column<uint8_t> kind;              // IconKind as drawn
	Column<int32_t> place;             // index into order; -1: no instance
	Column<uint8_t> run;               // Run as drawn
	Column<float> blinkUntil;          // simulation seconds; 0: not blinking (PARITY icons I-9)
	Column<float> ownWidth;            // the instance's width while it is not blinked off
	std::vector<int32_t> lit;          // the units whose blink window is open
	int32_t limit = 0;                 // instances at most

	std::vector<int32_t> order;              // unit ids in draw order
	std::vector<IconInstance> instances;     // parallel to order
	std::vector<int32_t> contacts;           // places that are radar contacts, ascending
	std::vector<int32_t> pending;            // units an event named since the last apply
	std::vector<SlotRange> dirty;            // instance ranges the GPU lacks
	uint32_t bornCount = 0;
	uint32_t newestBorn = 0;                 // the largest creation number in the order at the last rebuild or append
	uint8_t tailRun = 0;                     // the latest run in the order: an append in an earlier run needs a rebuild
	uint32_t changes = 0;                    // moves when order or instances change
	bool rebuild = true;                     // the whole set is to be made again
	int32_t inserts = 0;                     // how many units ApplyIcon may still put inside the order; the adapter sets it each frame

	void Init(int32_t maxIds, int32_t maxInstances);
};

void IconCreated(IconState& state, int32_t id);     // takes a creation number
void IconSeen(IconState& state, int32_t id);        // one at first sight, when it has none
void IconDying(IconState& state, int32_t id);       // its creation number is forgotten; it keeps its place until the next rebuild
void IconGone(IconState& state, int32_t id);        // its instance leaves at once, its creation number is forgotten
void IconMark(IconState& state, int32_t id);        // rewrite this unit at the next apply
// Queue only changed overlay or transport state. Some changes have no draw event.
void RefreshIconStatus(IconState& state, int32_t slot, const IconUnitFacts& unit);
void IconMarkAll(IconState& state);                 // players, options, switch: rebuild
int32_t IconHoles(const IconState& state);          // order entries whose unit left; a rebuild closes them
// makes the whole set from the facts of every candidate unit
void RebuildIcons(IconState& state, const IconConfig& config, const IconParams& params,
                  std::span<const IconUnitFacts> facts, std::span<const IconClass> classes, std::span<const Paint> paints);
// rewrites one pending unit; false: its place is inside the order and `inserts` is used up, so a rebuild is due
bool ApplyIcon(IconState& state, const IconConfig& config, const IconParams& params, const IconUnitFacts& unit,
               const IconClass* cls, const Paint& paint);
// an own unit's icon blinks off and on after a hit (PARITY icons I-9); only units shown as Full blink
void BlinkStart(IconState& state, const IconViewConfig& view, int32_t id, float seconds);
void BlinkStep(IconState& state, const IconViewConfig& view, float seconds);   // hides and restores widths
bool BlinkHidden(const IconViewConfig& view, float until, float seconds);       // in the hidden half of a cycle

} // namespace KT1::Core::IconLexicon

#endif
