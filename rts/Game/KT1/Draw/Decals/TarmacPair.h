/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace KT1::FxDecals::Plate {

// A native tarmac never forces its height or wraps UVs. In the upload copy only,
// modes -1 and -2 carry a preceding mask's offset, visibility and decay. Keep the
// saved GroundDecal and the existing instance stride unchanged.
template<class Decal>
bool Native(const Decal& d)
{
	return d.info.type == static_cast<unsigned int>(Decal::Type::DECAL_PLATE)
		&& d.userDefined[1].x > 0.0f && d.forceHeightMode == 0.0f
		&& d.rot == 0.0f && d.uvWrapDistance == 0.0f;
}

template<class Decal>
bool Compatible(const Decal& d, const Decal& prior)
{
	if (!Native(prior) || prior.visMult <= 0.0f || prior.alpha <= 0.0f)
		return false;
	// Require the same tile, relief and zoom curve. A different material in
	// between always breaks the chain, preserving its original draw order.
	if (d.texMainOffsets != prior.texMainOffsets || d.texNormOffsets != prior.texNormOffsets ||
	    d.tintColor.i != prior.tintColor.i ||
	    d.userDefined[0] != prior.userDefined[0] || d.userDefined[1] != prior.userDefined[1])
		return false;
	const auto size = d.posBR - d.posTL;
	const auto other = prior.posBR - prior.posTL;
	const auto delta = d.posTL - prior.posTL;
	if (size.x <= 0.0f || size.y <= 0.0f ||
	    std::abs(size.x - other.x) > 0.01f || std::abs(size.y - other.y) > 0.01f ||
	    std::abs(delta.x) >= size.x || std::abs(delta.y) >= size.y)
		return false;
	return true;
}

template<class Decal>
void Pair(Decal& d, const Decal& prior, const Decal* first)
{
	if (!Compatible(d, prior))
		return;

	// In an evenly spaced row A B C, a fading B can expose A under C.
	// A shares C's opacity and sits two offsets away. Send no extra data.
	const auto delta = d.posTL - prior.posTL;
	bool fadingMiddle = false;
	if (prior.alphaFalloff > 0.0f && first != nullptr && d.alphaFalloff == 0.0f &&
	    first->alphaFalloff == 0.0f && first->alpha == d.alpha && first->visMult == d.visMult &&
	    Compatible(d, *first)) {
		const auto step = prior.posTL - first->posTL;
		fadingMiddle = std::abs(delta.x - step.x) <= 0.01f && std::abs(delta.y - step.y) <= 0.01f;
	}
	d.forceHeightMode = fadingMiddle ? -2.0f : -1.0f;
	d.refHeight = delta.x;
	d.minHeight = delta.y;
	d.maxHeight = prior.alpha * prior.visMult;
	d.uvWrapDistance = prior.alphaFalloff * prior.visMult;
	d.uvTraveledDistance = prior.createFrameMax;
}

// Refresh the next plate, and its successor if the middle plate is fading.
// Changing either outer plate can end the three-plate match.
template<class Buffer, class Decal>
void Upload(Buffer& vbo, const std::vector<Decal>& decals, std::size_t first, std::size_t count)
{
	if (first + count < decals.size() && Native(decals[first + count])) {
		++count;
		if (first + count < decals.size() && decals[first + count - 1].alphaFalloff > 0.0f && Native(decals[first + count]))
			++count;
	}
	const auto* src = decals.data() + first;
	const auto* data = src;
	static std::vector<Decal> scratch;
	for (std::size_t i = (first == 0 ? 1u : 0u); i < count; ++i) {
		if (!Native(src[i]))
			continue;
		if (data == src) {
			scratch.assign(src, src + count);
			data = scratch.data();
		}
		const auto pos = first + i;
		Pair(scratch[i], decals[pos - 1], pos >= 2 ? &decals[pos - 2] : nullptr);
	}
	vbo.SetBufferSubData(first * sizeof(Decal), count * sizeof(Decal), data);
}

}
