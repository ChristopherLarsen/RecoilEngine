// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
// KT1 engine-free
#include "AlertQueue.h"

#include <algorithm>
#include <utility>

namespace KT1::Audio {
namespace {

constexpr double ElmosPerMapUnit = 8.0; // REQ OUT-0001, as in snd_alerts.lua.
constexpr double RetentionSeconds = 60.0; // UI-GAP-001 R3, as in snd_alerts.lua.
constexpr std::size_t MaxLogEntries = 200; // DESIGN: existing snd_alerts.lua log bound.

} // namespace

AlertQueue::AlertQueue(AlertConfig config, AlertHooks hooks)
	: config(std::move(config))
	, hooks(std::move(hooks))
{
	const double radius = this->config.mergeRadiusMapUnits * ElmosPerMapUnit;
	mergeRadiusSquared = radius * radius;
	for (std::size_t i = 0; i < this->config.severities.size(); ++i)
		ranks[this->config.severities[i]] = i + 1;
}

bool AlertQueue::Near(const std::optional<AlertPosition>& a, const std::optional<AlertPosition>& b) const
{
	if (!a || !b)
		return !a && !b;
	const double dx = a->x - b->x;
	const double dz = a->z - b->z;
	return dx * dx + dz * dz <= mergeRadiusSquared;
}

void AlertQueue::Note(const AlertEntry& entry, AlertStatus status, double time)
{
	std::optional<std::string> severity;
	if (entry.rank <= config.severities.size())
		severity = config.severities[entry.rank - 1];
	log.push_back({entry.id, entry.kind, status, time, std::move(severity), entry.position, entry.count});
	if (log.size() > MaxLogEntries)
		log.pop_front();
}

AlertResult AlertQueue::Request(const AlertRequest& request)
{
	const double now = hooks.now();
	const auto kind = config.kinds.find(request.kind);
	if (kind == config.kinds.end()) {
		auto entry = std::make_shared<AlertEntry>(AlertEntry{
			nextId++, request.kind, std::nullopt, 1, now, std::nullopt, std::nullopt, 1, AlertStatus::DroppedUnknown});
		Note(*entry, entry->status, now);
		return {entry, entry->status};
	}

	const auto override = request.severity ? ranks.find(*request.severity) : ranks.end();
	const std::size_t rank = override == ranks.end() ? ranks.at(kind->second.severity) : override->second;
	auto position = request.position;
	if (position && hooks.sanitize)
		position = hooks.sanitize(*position);
	if (hooks.transmission && hooks.transmission()) {
		auto entry = std::make_shared<AlertEntry>(AlertEntry{
			nextId++, request.kind, kind->second.event, rank, now, std::nullopt, position, 1,
			AlertStatus::DroppedTransmission});
		Note(*entry, entry->status, now);
		return {entry, entry->status};
	}

	for (auto i = entries.rbegin(); i != entries.rend(); ++i) {
		auto& entry = **i;
		if (request.spaced && entry.status != AlertStatus::Queued) continue;
		if (entry.kind == request.kind && now - *entry.last <= config.mergeWindowSeconds && Near(entry.position, position)) {
			entry.last = now;
			++entry.count;
			if (position)
				entry.position = position;
			entry.rank = std::max(entry.rank, rank);
			Note(entry, AlertStatus::Merged, now);
			return {*i, AlertStatus::Merged};
		}
	}
	auto entry = std::make_shared<AlertEntry>(AlertEntry{
		nextId++, request.kind, kind->second.event, rank, now, now, position, 1, AlertStatus::Queued});
	entries.push_back(entry);
	return {entry, entry->status};
}

void AlertQueue::Step()
{
	const double now = hooks.now();
	entries.erase(std::remove_if(entries.begin(), entries.end(), [now](const auto& entry) {
		return entry->status != AlertStatus::Queued && !(now - *entry->last <= RetentionSeconds);
	}), entries.end());
	if (now < busyUntil)
		return;

	while (true) {
		std::shared_ptr<AlertEntry> best;
		for (const auto& entry : entries) {
			if (entry->status != AlertStatus::Queued)
				continue;
			if (now - entry->time > config.staleSeconds) {
				entry->status = AlertStatus::DroppedStale;
				Note(*entry, entry->status, entry->time);
			} else if (!best || entry->rank > best->rank || (entry->rank == best->rank && entry->id < best->id)) {
				best = entry;
			}
		}
		if (!best)
			return;

		const auto duration = hooks.play(*best);
		best->status = AlertStatus::Played;
		Note(*best, best->status, best->time);
		if (duration && *duration > 0) {
			busyUntil = now + *duration + config.gapSeconds;
			return;
		}
	}
}

std::vector<std::shared_ptr<const AlertEntry>> AlertQueue::Entries() const
{
	return {entries.begin(), entries.end()};
}

} // namespace KT1::Audio
