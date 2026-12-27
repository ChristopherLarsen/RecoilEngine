/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The style sheets' decorator `plate`: a Bulkhead plate (Core/HudKit/Plate.h) drawn on an element's box.
//   decorator: plate(<top> <bottom> [<light> <dark> <cover> [<edge> <line> [<reach>]]]);
// top, bottom: the gradient; light, dark: the level bands over it, `band` 2 dp each; cover: over both; edge, line: the edge's colour
// and width; reach: how far it goes out on the left. The cut corners are the element's border-radius, one length a corner.

#ifndef KT1_UI_PLATE_DECORATOR_H
#define KT1_UI_PLATE_DECORATOR_H

#include <RmlUi/Core/Decorator.h>

namespace KT1 {

Rml::UniquePtr<Rml::DecoratorInstancer> PlateInstancer();

} // namespace KT1

#endif
