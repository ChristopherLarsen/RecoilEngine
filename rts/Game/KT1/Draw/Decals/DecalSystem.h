/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the system's class, shared by its engine files (LUA-FREE D16): KT1FxDecals.cpp (life, steps, scorch and
// dressing), DecalTracksFeed.cpp (the units the tracks follow), DecalEngine.cpp (the engine's ground decals),
// DecalsApi.cpp (API and bridge). The logic is engine-free (DecalRequest.h, Dressing.h, TrackMarks.h).

#ifndef KT1_DECAL_SYSTEM_H
#define KT1_DECAL_SYSTEM_H

#include <string>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Draw/Decals/DecalRequest.h"
#include "Game/KT1/Draw/Decals/Dressing.h"
#include "Game/KT1/Draw/Decals/TrackMarks.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::FxDecals {

struct FxDecalsConfig {               // game/data/kt1/fxdecals.json (absent: these values)
	ScorchConfig scorch;
	DressingConfig dressing;
	TrackConfig tracks;
	bool criteria_deaths = true;      // DESIGN: a unit's death mark is the criteria effects' (they ask by ScorchDeath)
	template<class S> void Describe(S& s) {
		s.Object("scorch", [&](auto& o) { scorch.Describe(o); });
		s.Object("dressing", [&](auto& o) { dressing.Describe(o); });
		s.Object("tracks", [&](auto& o) { tracks.Describe(o); });
		s.Field("criteria_deaths", criteria_deaths);
	}
};

// what the reads say of a live decal (Spring.KT1.FxDecals.Info, Near)
struct DecalInfo {
	MarkKind kind = MarkKind::Scorch;
	float x = 0.0f, z = 0.0f;
	float size = 0.0f;                // the longer side, elmos
	float cutoff = 0.0f;              // elmos of camera zoom; 0: none
	float lifeS = 0.0f;               // seconds; 0: until removed
	bool concealed = false;           // hidden by the observer's intel, not a zoom cutoff
};

// the engine's decal of each of the logic's handles (DecalEngine.cpp)
class EngineDecals {
public:
	const std::unordered_map<uint32_t, DecalInfo>& Infos() const { return infos; }
	bool Apply(const DecalRequest& request);        // false: the engine would not make the mark
	void Run(DecalOutput& out);                     // applies and empties the requests
	void RemoveAll();
	void Forget() { ids.clear(); infos.clear(); }   // the engine's decals were switched: they are gone

private:
	std::unordered_map<uint32_t, uint32_t> ids;     // handle -> engine decal id
	std::unordered_map<uint32_t, DecalInfo> infos;  // handle -> what it was made as
};

namespace Engine {
void DropRestoredTerrain();
std::vector<std::string> KnownTextures();
std::string MapBiome(const std::string& fallback = {}); // authored biome in the mounted map metadata
// the decal rates of gamedata/render_values.lua (RateRows); empty: the game ships none
std::vector<RateRow> GameRates(float fallback);
bool MapNumber(const std::string& key, float& value);   // a number of the map's mapinfo.lua; false: none
bool DecalsOn();                                    // engine config GroundDecals
bool SpotSeen(float x, float y, float z);           // in the viewer's sight (a full-view spectator sees all)
int Observer();                                      // -1 full view, -2 no valid observer
void SetTreads(int32_t unit, bool on);              // Spring.SetUnitLeaveTracks
void SetFade(float nearDist, float farDist);        // Spring.SetGroundDecalDistanceFade; nothing on an engine without it
std::string_view TerrainName(float x, float z);
bool TakesTracks(float x, float z);                 // the ground type's receiveTracks
bool InView(float x, float y, float z, float radius);
bool ConfigNumber(const std::string& key, float& value);   // false: unset or not a number
bool ModNumber(const std::string& key, float& value);
bool AllIconsTold();                                // the icon drawer's answer, engine config KT1AllIcons
std::vector<FeatureSpot> Features();                // every live feature: id, def name, position, reclaimable
bool FeatureAt(int32_t feature, float x, float z);  // that feature still lives where it stood
bool DecalDiagOn();                                 // the dev decal diagnostic: config KT1DecalDiag or mod option dev_mode
}

class System final : public Rule, public DrawSystem {
public:
	System();

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;
	void Start() override;
	void ConfigReloaded() override;
	void PushLua(lua_State* L) override;

	// DrawSystem
	const char* Name() const override;
	unsigned Phases() const override;
	int Order() const override;
	bool Active() const override { return Enabled(); }
	void Resumed() override;
	void Draw(const DrawContext& ctx) override;
	void Kill() override;

	// the API (DecalsApi.h)
	static System* Running();                       // nullptr while the system is not on
	bool CanSubmitTextures(std::span<const std::string_view> textures) const;
	uint32_t Submit(const DecalRequest& request);
	uint32_t TestDecal(const DecalRequest& request);     // dev scenes: a dressing decal of its own cut-off (AddCutDecal)
	float LastZoom() const { return lastZoom; }
	bool ScorchDeath(float x, float z, float size, float lifeS, float alpha);
	const ScorchState& Scorch() const { return scorch; }
	const TrackState& Tracks() const { return tracks; }
	const DressingState& Dressing() const { return dressing; }
	const std::string& Biome() const { return biome; }
	const EngineDecals& Decals() const { return engine; }
	int32_t Walkers(TrackKind kind) const;
	int32_t Legs(int32_t defId) const {
		return (defId >= 0 && defId < static_cast<int32_t>(unitDefs.size())) ? unitDefs[defId].legs : 0;
	}
	float FadeFar() const { return fadeFar; }
	bool EveryUnitIsAnIcon() const { return icons.allIcons; }
	std::vector<Contact>& FeetForLua() { return feetForLua; }     // contacts the engine's unit effects did not take
	void KeepFeetForLua();                          // the newest of this frame's and the waiting ones

private:
	// KT1FxDecals.cpp
	bool Prepare(const DrawContext& ctx);           // false: not ready
	void ReadDefs(const DrawContext& ctx);
	void PublishTreadCuts();                        // RND-006 R4: the engine tracks' cut-off and life by unit def
	void PlaceTerrain();
	void ReadTextures();
	static bool ZoomElmos(const DrawContext& ctx, float& elmos);
	void ReadOptions(float now);
	void Genesis(const DrawContext& ctx);
	float Now(int32_t step) const;
	MarkWorld World();
	static float GroundOf(void* ctx, float x, float z);
	static void NormalOf(void* ctx, float x, float z, float (&normal)[3]);

	// DecalTracksFeed.cpp
	void FeedUnits(const DrawContext& ctx);         // adds and removes the units the tracks follow
	void FeedTracks(const DrawContext& ctx, int32_t from, int32_t to);     // the sim steps this frame covers
	void SwitchEngineTracks(const DrawContext& ctx);
	void Tint(size_t from);                         // the biome's tint on the track marks from this request on
	void DropUnits();

	FxDecalsConfig config;
	ScorchState scorch;
	DressingState dressing;
	TrackState tracks;
	DecalOutput out;
	EngineDecals engine;
	std::vector<Core::Fx::Scorch> events;           // since the last step, in order
	struct HeldScorch { Core::Fx::Scorch event; float born; };
	std::vector<HeldScorch> unseen;           // 20-008: marks out of the viewer's sight, made when the spot is seen
	struct HeldDeath { float x, z, size, lifeS, alpha, born; };
	std::vector<HeldDeath> unseenDeaths;            // 20-008: the same for death marks
	std::vector<Core::Fx::UnitDefFx> unitDefs;      // by unit def id, the track descriptor's defaults filled in
	std::vector<int32_t> followed;                  // by unit id: the def the tracks follow it as; -1: none
	std::vector<int32_t> followedIds;               // those ids, ascending
	std::vector<WalkerIn> walkers;
	std::vector<Core::Fx::TrackSample> feet;        // as walkers: their feet at the step's start
	std::vector<Contact> contacts;
	std::vector<Contact> feetForLua;                // until Spring.KT1.FxDecals.Feet() takes them
	std::vector<TreadCandidate> treaders;
	IconView icons;                                 // the options' part every state_every_s, allIcons per frame
	float sentNear = -1.0f, sentFar = -1.0f;        // the fade last given to the engine
	void ApplyFade(bool ask = true);                // ask: read the icon drawer's answer first
	std::string biome;
	float nextOptions = 0.0f, fadeFar = -1.0f, dressingAlpha = 0.9f, lastZoom = -1.0f;
	double nextZoomMs = 0.0;
	int32_t lastStep = -1;
	std::vector<std::string> availableTextures;
	std::vector<DecalPair> mapPairs;                // map decals standing in for a feature, until it goes
	std::vector<uint32_t> goneMapDecals;            // row indices of map decals whose feature went (kept over re-lays)
	bool prepared = false, decalsOn = true, warned = false;
};

} // namespace KT1::FxDecals

#endif
