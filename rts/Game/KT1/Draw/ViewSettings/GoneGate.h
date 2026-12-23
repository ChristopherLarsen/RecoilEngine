/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ViewSettings, for the feature drawer: the distance and zoom rules of a feature that is gone but still drawn
// (Core/DrawHost/GoneFeatures.h). Without a running ViewSettings nothing is hidden.

#ifndef KT1_DRAW_VIEWSETTINGS_GONEGATE_H
#define KT1_DRAW_VIEWSETTINGS_GONEGATE_H

#include "Game/KT1/Core/ViewSettings/ViewCullState.h"

namespace KT1::ViewSet {

Core::View::FeatureGate GateOf(int feature);   // before the feature's id is forgotten
bool GateHides(const Core::View::FeatureGate& gate, float cameraDist);
bool ShadowsFar();                             // the zoom is past the shadows' cut

} // namespace KT1::ViewSet

#endif
