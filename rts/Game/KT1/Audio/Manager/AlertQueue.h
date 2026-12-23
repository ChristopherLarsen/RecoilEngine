// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace KT1::Audio {

struct AlertPosition {
	double x;
	double z;
};

struct AlertKind {
	std::string event;
	std::string severity;
};

struct AlertConfig {
	double staleSeconds;
	double mergeRadiusMapUnits;
	double mergeWindowSeconds;
	double gapSeconds;
	std::vector<std::string> severities;
	std::unordered_map<std::string, AlertKind> kinds;
};

enum class AlertStatus { Queued, Played, Merged, DroppedStale, DroppedTransmission, DroppedUnknown };

struct AlertRequest {
	std::string kind;
	std::optional<std::string> severity;
	std::optional<AlertPosition> position;
	bool spaced = false;   // the caller spaces its repeats: merge only into one still waiting, never into one already played
};

struct AlertEntry {
	std::uint64_t id;
	std::string kind;
	std::optional<std::string> event;
	std::size_t rank;
	double time;
	std::optional<double> last;
	std::optional<AlertPosition> position;
	std::size_t count;
	AlertStatus status;
};

struct AlertLogEntry {
	std::uint64_t id;
	std::string kind;
	AlertStatus status;
	double time;
	std::optional<std::string> severity;
	std::optional<AlertPosition> position;
	std::size_t count;
};

struct AlertHooks {
	std::function<double()> now;
	std::function<std::optional<double>(const AlertEntry&)> play;
	std::function<bool()> transmission;
	std::function<std::optional<AlertPosition>(const AlertPosition&)> sanitize;
};

struct AlertResult {
	std::shared_ptr<const AlertEntry> entry;
	AlertStatus status;
};

class AlertQueue {
public:
	AlertQueue(AlertConfig config, AlertHooks hooks);
	AlertQueue(const AlertQueue&) = delete;
	AlertQueue& operator=(const AlertQueue&) = delete;

	AlertResult Request(const AlertRequest& request);
	void Step();
	const std::deque<AlertLogEntry>& Log() const { return log; }
	// Membership is sampled here. Previously returned entries retain their identity across changes.
	std::vector<std::shared_ptr<const AlertEntry>> Entries() const;
	double BusyUntil() const { return busyUntil; }

private:
	bool Near(const std::optional<AlertPosition>& a, const std::optional<AlertPosition>& b) const;
	void Note(const AlertEntry& entry, AlertStatus status, double time);

	AlertConfig config;
	AlertHooks hooks;
	std::unordered_map<std::string, std::size_t> ranks;
	std::vector<std::shared_ptr<AlertEntry>> entries;
	std::deque<AlertLogEntry> log;
	std::uint64_t nextId = 1;
	double busyUntil = -std::numeric_limits<double>::infinity();
	double mergeRadiusSquared;
};

} // namespace KT1::Audio
