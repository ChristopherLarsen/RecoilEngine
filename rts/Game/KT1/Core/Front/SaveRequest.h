/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_FRONT_SAVE_REQUEST_H
#define KT1_CORE_FRONT_SAVE_REQUEST_H

#include <atomic>
#include <memory>
#include <string>

namespace KT1::Core::Front {

// The main thread hands the name and optional sidecars to the one queued save
// command. Only the completion flag crosses back from the compression job.
struct SaveRequest {
	enum class Status { Waiting, Writing, Saved, Failed };
	using Ptr = std::shared_ptr<SaveRequest>;
	std::string path, note, ui;
	std::atomic<Status> status{Status::Waiting};

	static Ptr Prepare(const std::string& path) {
		if (auto request = queued.lock()) {
			if (request->path == path) return request;
			request->status = Status::Failed;
		}
		auto request = std::make_shared<SaveRequest>();
		request->path = path;
		queued = request;
		return request;
	}

	static Ptr Take(const std::string& path) {
		auto request = queued.lock();
		if (!request || request->path != path) return {};
		queued.reset();
		request->status = Status::Writing;
		return request;
	}

	bool Failed(bool timedOut) const {
		const auto s = status.load();
		return s == Status::Failed || (timedOut && s == Status::Waiting);
	}

private:
	static inline std::weak_ptr<SaveRequest> queued;
};

} // namespace KT1::Core::Front

#endif
