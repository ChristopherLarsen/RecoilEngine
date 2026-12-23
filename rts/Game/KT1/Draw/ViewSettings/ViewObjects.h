/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ViewSettings: the parts that act on units and map features through their draw masks: model removal by size class,
// wreck removal, shadows by zoom and prop distances. Core decides (ViewCullState.h); this writes the masks.

#ifndef KT1_DRAW_VIEW_OBJECTS_H
#define KT1_DRAW_VIEW_OBJECTS_H

#include <map>
#include <set>
#include <vector>

#include "ViewNow.h"
#include "ViewShared.h"

#include "Game/KT1/Host/ViewDoor/ViewDoor.h"
#include "System/Misc/SpringTime.h"

namespace KT1::ViewSet {

class ViewObjects {
public:
	void Init(const ViewOptions& o);         // once per game: the unit defs
	// the parts' state from nothing: every live object arrives again (first frame, and after a switch back on)
	void Begin(const ViewNow& now);
	void Update(const ViewNow& now);
	void Release();                          // everything this class hid or changed goes back
	float LongestPropCut() const { return longestCut; }   // elmos
	// RND-004 F/K reads: a prop's alpha (props pop: 1 drawn, 0 hidden) and the cut that hid it ("kind": its kind's distance,
	// "zoom": the zoom gate, "none"); false: not a prop of this class
	bool PropFade(int id, float& alpha, const char*& by) const;
	// RND-003 B/G/H reads: the drawn detail level of a unit or feature model: 0 the model (our models have one level), 1 removed
	// by its zoom (icon or nothing); -1: not judged here
	int LodLevel(bool feature, int id) const;
	static const ViewObjects* Current();     // the running instance (Begin to Release); null otherwise
	Core::View::FeatureGate GateOf(int feature) const { return Core::View::GateOf(wrecks, props, feature); }
	bool GateHides(const Core::View::FeatureGate& gate, float cameraDist) const { return Core::View::GateHides(wrecks, props, gate, cameraDist); }
	int PropCount() const { return props.index.Size(); }

private:
	void BuildZooms();
	void Apply(const ViewDoor::Change& c);
	void UnitArrived(int id);
	void FeatureArrived(int id, bool atStart);
	void FeatureGone(int id);
	void AddProp(int id, const ViewDoor::FeatureFacts& f, bool atStart);
	void ShadowOne(bool feature, int id);
	void StartShadowSweeps();
	void StepShadowSweeps();
	float ShadowCut() const;                 // mu of camera zoom
	void UpdateShadows(const ViewNow& now);
	void UpdateCulls(const ViewNow& now);
	void UpdateProps(const ViewNow& now);
	// writes the masks of `writes`
	void WriteCull(Core::View::CullState& state, bool feature);
	void WriteProps();

	ViewOptions opt;
	std::vector<ViewDoor::UnitDefFacts> defs;
	std::vector<float> unitZoom;             // by unit def id; below 0: not listed
	std::map<int, Core::View::WreckZoom> wreckZoom;   // by feature def id
	std::map<int, float> propCut;            // by feature def id, from the first feature of the def seen
	int detail = 1;
	bool propsPassed = false;                // a distance pass ran, at propsAt
	spring_time propsAt;
	float propScale = 0;
	float longestCut = 0;

	Core::View::CullState models, wrecks;
	Core::View::PropState props;
	std::set<int32_t> units, features;       // what has arrived
	std::set<int32_t> startFeatures;         // features of the map's start, kept across Begin
	std::vector<ViewDoor::Change> changes;
	std::vector<Core::View::MaskWrite> writes;
	std::vector<int32_t> swept;
};

} // namespace KT1::ViewSet

#endif
