/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

class CCamera;
class float3;

namespace KT1::AsyncView {
	void Target(const float3& pos, float remainingMs, float exponent);
	void World(const CCamera& view, int tick);
	void Overlay(int x, int y);
	void SoftwareCursor();
	void Complete();
	void BeginStep();
	void EndStep();
	void Presented();
	void Shutdown();
}
