/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Opt-in D13 GPU submission evidence for the draw captured by the PNG writer.
#include "Game/KT1/Draw/OrderLines/RibbonSubmission.h"

#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonBook.h"
#include "Rendering/GL/myGL.h"
#include "System/Log/ILog.h"

namespace KT1::OrderLinesRibbons {
namespace OG = Core::OrderGeom;

void LogRibbonSubmission(uint32_t draw, unsigned int buffer, const OG::RibbonBook& book, bool instances) {
#ifndef HEADLESS
	struct GpuInstance {
		std::array<float, RIBBON_GEOMETRY_WORDS> geometry;
		std::array<uint32_t, RIBBON_UNIT_DATA_WORDS> unitData;
	};
	static_assert(sizeof(GpuInstance) == RIBBON_INSTANCE_STRIDE);
	struct SlotIdentity {
		const char* kind = "empty";
		int unit = -1, index = 0;
	};
	std::vector<SlotIdentity> slots(book.slots.high);
	// A removed group retains its last submission until its queued slot is cleared.
	for (const OG::RGroup& group : book.grouper.pool) {
		if (group.first < 0) continue;
		for (int i = 0; i < group.nInst; ++i) {
			const int at = group.first + i;
			slots[at] = {"unit", book.unitOf[at], i + 1};
		}
	}
	for (const auto& [beacon, ferry] : book.ferries) {
		if (ferry.first < 0) continue;
		for (int i = 0; i < ferry.nInst; ++i) slots[ferry.first + i] = {"ferry", beacon, i + 1};
	}
	const int hover = book.HoverKey();
	const SlotIdentity hoverSlot = hover > 0 && hover <= book.slots.high ? slots[hover - 1] : SlotIdentity{};
	LOG("[D13SUBMIT] arm=native draw=%u high=%d pending=%u dirty=%u hoverSlot=%d hoverKind=%s hoverUnit=%d hoverLeg=%d",
		draw, book.slots.high, static_cast<unsigned>(book.PendingSlots()), static_cast<unsigned>(book.DirtyReads()),
		hover, hoverSlot.kind, hoverSlot.unit, book.HoverLeg());

	if (!instances) return;
	// Read the exact instance stream just submitted, including holes and the four unsigned instData words.
	std::vector<GpuInstance> gpu(slots.size());
	GLint previous = 0;
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous);
	glBindBuffer(GL_ARRAY_BUFFER, buffer);
	glGetBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(gpu.size() * RIBBON_INSTANCE_STRIDE), gpu.data());
	glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previous));
	for (unsigned at = 0; at < gpu.size(); ++at) {
		std::string data;
		for (const float field : gpu[at].geometry) {
			char value[32];
			std::snprintf(value, sizeof(value), "%.9g", static_cast<double>(field));
			if (!data.empty()) data += ',';
			data += value;
		}
		for (const uint32_t field : gpu[at].unitData) data += "," + std::to_string(field);
		const SlotIdentity& row = slots[at];
		LOG("[D13INST] arm=native draw=%u slot=%u kind=%s unit=%d i=%d data=%s",
			draw, at, row.kind, row.unit, row.index, data.c_str());
	}
#else
	(void)draw; (void)buffer; (void)book; (void)instances;
#endif
}

} // namespace KT1::OrderLinesRibbons
