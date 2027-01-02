/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW: BlockMesh.h

#include "BlockMesh.h"

#include <chrono>
#include <future>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/UnitMaterial/BlockCut.h"
#include "Game/KT1/Draw/UnitMaterial/UnitArtShade.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/3DModelVAO.hpp"
#include "Rendering/Models/ModelsLock.h"
#include "Sim/Units/Unit.h"            // KT1 lint: allow draw-sim-include reads the draw unit
#include "Sim/Units/UnitDef.h"         // KT1 lint: allow draw-sim-include the models of the definitions
#include "Sim/Units/UnitDefHandler.h"  // KT1 lint: allow draw-sim-include the models of the definitions
#include "System/Log/ILog.h"

namespace KT1::BlockMesh {
namespace {

using Core::Fx::Vec3;
using Clock = std::chrono::steady_clock;

constexpr float MARK = 777.0f;        // DESIGN: the shaders know a cut mesh by it (over 700)

struct Mesh {
	const S3DModel* model = nullptr;
	std::vector<SVertexData> vertices;
	std::vector<uint32_t> indices;
	size_t blocks = 0;
	float ms = 0.0f;
};
struct Range { uint32_t modelStart = 0, start = 0, count = 0; };   // modelStart: tells a model that was loaded anew
struct State {
	std::vector<const S3DModel*> todo, open;                // to cut; to show from both sides
	std::unordered_map<const S3DModel*, Range> ranges;      // changed on the main thread before the frame draws
	const S3DModelVAO* owner = nullptr;                     // the buffers they lie in
	std::future<Mesh> work;
	size_t bytes = 0;
};
State s;

float MsSince(Clock::time_point from) { return std::chrono::duration<float, std::milli>(Clock::now() - from).count(); }

SVertexData Between(const SVertexData& a, const SVertexData& b, const SVertexData& c, float u, float v) {
	SVertexData out = a;
	const float w = 1.0f - u - v;
	out.pos = a.pos * w + b.pos * u + c.pos * v;
	out.normal = (a.normal * w + b.normal * u + c.normal * v).SafeNormalize();
	for (size_t i = 0; i < SVertexData::NUM_MODEL_UVCHANNS; ++i)
		out.texCoords[i] = a.texCoords[i] * w + b.texCoords[i] * u + c.texCoords[i] * v;
	return out;
}

// reads the model alone: runs beside the frame
Mesh Cut(const S3DModel* model) {
	const auto start = Clock::now();
	Mesh out;
	out.model = model;
	std::vector<Vec3> corners;
	std::vector<const SVertexData*> from;
	for (int i = 0; i < model->numPieces; ++i) {
		const S3DModelPiece* piece = model->GetPiece(i);
		const auto& vertices = piece->GetVerticesVec();
		const auto& order = piece->GetIndicesVec();
		for (size_t k = 0; k + 2 < order.size(); k += 3) {   // DESIGN: three corners to a face
			for (size_t c = k; c < k + 3; ++c) {             // DESIGN: the same
				const SVertexData& v = vertices[order[c]];
				const float3 p = piece->bposeTransform * v.pos;
				corners.push_back({p.x, p.y, p.z});
				from.push_back(&v);
			}
		}
	}
	const auto cut = Core::UnitMaterial::CutIntoBlocks(corners);
	auto& [_, vertices, indices, blocks, ms] = out;
	blocks = cut.blocks.size();
	std::vector<uint32_t> fan;
	std::unordered_map<uint64_t, uint32_t> known;          // a corner of the model's own in one block: shared by its faces
	std::unordered_map<const SVertexData*, uint32_t> numbers;
	for (const auto& face : cut.faces) {
		const auto& block = cut.blocks[face.block];
		const SVertexData* const* c = &from[static_cast<size_t>(face.from) * 3];
		fan.clear();
		for (uint32_t i = 0; i < face.count; ++i) {
			const auto& p = cut.corners[face.first + i];
			const int own = p.u == 0.0f && p.v == 0.0f ? 0 : (p.u == 1.0f ? 1 : (p.v == 1.0f ? 2 : -1));   // DESIGN: which corner of the face, -1: a cut one
			const auto add = [&] {
				SVertexData v = Between(*c[0], *c[1], *c[2], p.u, p.v);
				v.sTangent = {block.middle.x, block.middle.y, block.middle.z};
				v.tTangent = {block.turn, cut.reach, MARK};
				vertices.push_back(v);
				return static_cast<uint32_t>(vertices.size() - 1);
			};
			if (own < 0) { fan.push_back(add()); continue; }
			const uint32_t number = numbers.try_emplace(c[own], static_cast<uint32_t>(numbers.size())).first->second;
			const auto [at, fresh] = known.try_emplace((static_cast<uint64_t>(number) << 32u) | static_cast<uint32_t>(face.block), 0u);
			if (fresh) at->second = add();
			fan.push_back(at->second);
		}
		for (size_t i = 1; i + 1 < fan.size(); ++i)            // both ways round: a block on its way shows its inside
			indices.insert(indices.end(), {fan[0], fan[i], fan[i + 1], fan[0], fan[i + 1], fan[i]});
	}
	ms = MsSince(start);
	return out;
}

// only numbers of the model's own corners: about 24 bytes a face, and no work worth a thread
void TurnOver() {
	if (s.open.empty()) return;
	auto lock = CModelsLock::GetScopedLock();
	S3DModelVAO& vao = S3DModelVAO::GetInstance();
	for (const S3DModel* model : s.open)
		if (const auto at = s.ranges.find(model); at != s.ranges.end()) at->second.start = vao.AppendBothSides(model, at->second.count);
	vao.UploadVBOs();
	s.open.clear();
}

} // namespace

void Want(int unitDefID) {
	if (!S3DModelVAO::IsValid()) return;
	if (const S3DModelVAO* vao = &S3DModelVAO::GetInstance(); vao != s.owner) s.ranges.clear(), s.owner = vao, s.bytes = 0;
	const UnitDef* def = unitDefHandler->GetUnitDefByID(unitDefID);
	const S3DModel* model = def != nullptr ? def->LoadModel() : nullptr;
	if (model == nullptr) return;
	const auto [at, fresh] = s.ranges.try_emplace(model);
	if (!fresh && at->second.modelStart == model->indxStart) return;
	at->second = {model->indxStart, 0, 0};                  // no mesh yet
	(UnitArtShade::BuildLookOfDef(unitDefID) == Core::UnitMaterial::BuildLook::Frame ? s.open : s.todo).push_back(model);
}

void Step() {
	TurnOver();
	if (s.work.valid()) {
		if (s.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
		const Mesh mesh = s.work.get();
		if (const auto at = s.ranges.find(mesh.model); at != s.ranges.end() && !mesh.indices.empty()) {
			const auto start = Clock::now();
			auto lock = CModelsLock::GetScopedLock();
			S3DModelVAO& vao = S3DModelVAO::GetInstance();
			at->second.start = vao.AppendMesh(mesh.vertices, mesh.indices);
			at->second.count = static_cast<uint32_t>(mesh.indices.size());
			vao.UploadVBOs();
			s.bytes += mesh.vertices.size() * sizeof(SVertexData) + mesh.indices.size() * sizeof(uint32_t);
			constexpr float MB = 1024.0f * 1024.0f;
			LOG("[KT1] BlockMesh: %s in %u blocks, cut in %.1f ms beside the frame, %.1f ms in it; %.1f MB for all so far", mesh.model->name.c_str(),
				static_cast<unsigned>(mesh.blocks), mesh.ms, MsSince(start), static_cast<float>(s.bytes) / MB);
		}
	}
	if (s.todo.empty()) return;
	s.work = std::async(std::launch::async, Cut, s.todo.back());
	s.todo.pop_back();
}

void End() {
	if (s.work.valid()) s.work.get();
	std::erase_if(s.ranges, [](const auto& r) { return r.second.count == 0; });   // one that was not finished is asked for again
	s.todo.clear();
	s.open.clear();
}

void Forget() {
	End();
	s.ranges.clear();
	s.owner = nullptr;
	s.bytes = 0;
}

bool RangeOf(const CUnit* unit, uint32_t& start, uint32_t& count) {
	if (!unit->beingBuilt || s.ranges.empty()) return false;
	const auto look = UnitArtShade::BuildLookOf(unit);
	if (look != Core::UnitMaterial::BuildLook::Blocks && look != Core::UnitMaterial::BuildLook::Frame) return false;
	if (s.owner != &S3DModelVAO::GetInstance()) return false;
	const auto it = s.ranges.find(unit->model);
	if (it == s.ranges.end() || it->second.count == 0 || it->second.modelStart != unit->model->indxStart) return false;
	start = it->second.start, count = it->second.count;
	return true;
}

} // namespace KT1::BlockMesh
