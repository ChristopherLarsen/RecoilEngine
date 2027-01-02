/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW: the cut meshes of the units that come together from blocks (BuildLook::Blocks; Core/UnitMaterial/BlockCut.h).
// A model is cut when its first site comes into view, beside the frame on a thread of its own, and its mesh is kept in the engine's
// model buffers: a unit under construction draws another range of them. ModelVertProgGL4.glsl moves the blocks. Until the mesh is
// there (a few frames) the shader shows the blocks without their flight, as it does far off.
// A framed unit (BuildLook::Frame) is open, so its far side shows too: the same range then holds its own faces both ways round.
#ifndef KT1_UNIT_MATERIAL_BLOCK_MESH_H
#define KT1_UNIT_MATERIAL_BLOCK_MESH_H

#include <cstdint>

class CUnit;

namespace KT1::BlockMesh {

// this definition is being built in view; main thread
void Want(int unitDefID);
// takes over what is cut and starts the next; main thread, before the frame draws
void Step();
// before the models go
void End();
// the buffers the meshes lie in are gone: none of them is used again, even if new buffers stand at the same address
void Forget();
// the cut or two-sided mesh of a unit under construction; false: it has none, or not yet
bool RangeOf(const CUnit* unit, uint32_t& start, uint32_t& count);

} // namespace KT1::BlockMesh
#endif
