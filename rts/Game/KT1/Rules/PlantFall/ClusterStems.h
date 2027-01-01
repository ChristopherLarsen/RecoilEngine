/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The single trees a cluster's model is built from: each child piece that names a single plant, and where it stands.

#ifndef KT1_RULES_PLANTFALL_CLUSTERSTEMS_H
#define KT1_RULES_PLANTFALL_CLUSTERSTEMS_H

#include <cstdint>
#include <vector>

#include "System/float3.h"

class CFeature;

namespace KT1::ClusterStems {

struct Child {
	int32_t def;    // the single plant's feature def
	float3 pos;     // where the piece stands now, in the world
};
std::vector<Child> Of(const CFeature& cluster);   // in the model's piece order; empty: a model without such pieces (scrub)

} // namespace KT1::ClusterStems

#endif
