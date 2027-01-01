/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: what the native HUD panels draw in the world, over it and on the overview map inside Lua's draw call-ins, the features in
// view, and the picture on screen as a file.

#ifndef KT1_HOST_HUD_SCENE_H
#define KT1_HOST_HUD_SCENE_H

#include "HudDraw.h"
#include "HudUnitReads.h"

#include <initializer_list>
#include <string>
#include <vector>

namespace KT1::HudScene {

using HudDraw::Rgba;
using HudUnits::Spot;

void DepthTest(bool on);
void GroundCircle(const Rgba& colour, float width, const Spot& at, float radius, int parts);    // gl.DrawGroundCircle
void Lines(const Rgba& colour, float width, std::initializer_list<Spot> ends);                  // GL_LINES
void Loop(const Rgba& colour, float width, std::initializer_list<HudUnits::Spot> corners);      // GL_LINE_LOOP on the screen
void Triangle(const Rgba& colour, float x, float y, float degrees, const Spot (&corners)[3]);   // turned about x, y
void Sprite(const std::string& file, const Rgba& colour, float x, float y, float half, float degrees = 0.0f);   // a square image on the screen, tinted, turned about its middle
void GroundDisc(const Rgba& colour, const Spot& at, float radius, int parts);                    // filled, over the ground's shape
void GroundSprite(const std::string& file, const Rgba& colour, const Spot& at, float half);     // the same flat in the world, its top to the north
void MapRing(const Rgba& colour, float x, float z, float radius, int parts);                    // inside DrawInMiniMap
void End();                                                                                     // line width 1, white

Spot OnScreen(const Spot& at);                                  // Spring.WorldToScreenCoords; z from 1: behind the camera
struct Wreck { Spot at; float metal = 0; };
std::vector<Wreck> WrecksInView();                              // Spring.GetVisibleFeatures(-1, 0, false, false) on the map with Material

std::optional<Spot> Ground(float x, float y);                  // Spring.TraceScreenRay(x, y, true, true) of a point from the view's top left: the overview map counts too
void SavePicture(int width, int height, const std::string& file);   // gl.SaveImage of the whole view
void MakeFolder(const std::string& folder);                     // Spring.CreateDir

} // namespace KT1::HudScene

#endif
