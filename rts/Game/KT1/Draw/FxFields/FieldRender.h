/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: the GL halves of the shields and the cloaks: one instanced draw of a unit sphere each.

#ifndef KT1_FIELD_RENDER_H
#define KT1_FIELD_RENDER_H

#include <memory>
#include <vector>

#include "Game/KT1/Draw/FxFields/Cloak.h"
#include "Game/KT1/Draw/FxFields/Shields.h"

namespace KT1 {

class FrameFacts;

namespace FxDraw {
struct FxGl;
}

namespace FxFields {

class ShieldRenderer {
public:
	ShieldRenderer();
	~ShieldRenderer();
	bool Init(const ShieldConfig& config);
	void Draw(const KT1::FxDraw::InstanceList<ShieldInstance>& list, const std::vector<HitTexel>& hits, const FrameFacts& facts, float now);
	void Kill();
private:
	std::unique_ptr<KT1::FxDraw::FxGl> gl;
	float hitFull[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // by look: the share of a hit's light time before it fades
	float hitReach[4] = {1.0f, 1.0f, 1.0f, 1.0f};  // by look: ShieldStyle::hit_reach
	unsigned hitBuffer = 0, hitTexture = 0;   // the patches of all shields drawn, one texel each
};

struct ScreenPart { int x, y, w, h; };          // pixels of the view

class CloakRenderer {
public:
	CloakRenderer();
	~CloakRenderer();
	bool Init(const CloakConfig& config);
	// refract: the picture behind is copied first and bent; only these parts of it, or with none the whole
	void Draw(const KT1::FxDraw::InstanceList<CloakInstance>& list, const FrameFacts& facts, float now, bool refract,
		const std::vector<ScreenPart>& parts);
	void Kill();
private:
	void CopyScreen(const std::vector<ScreenPart>& parts);
	std::unique_ptr<KT1::FxDraw::FxGl> gl;
	unsigned screen = 0;
	int screenW = 0, screenH = 0;
};

} // namespace FxFields
} // namespace KT1

#endif
