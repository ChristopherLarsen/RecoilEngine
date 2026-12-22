/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// What the HUD panels keep of the document between frames (engine-free). Ref is a weak reference to an element.
#include <cstddef>
#include <iterator>
#include <string>
#include <unordered_map>
#include <utility>

namespace KT1::Core::HudKit {
	// An element by its id, searched once while it stands. A miss is searched again every time: the element may appear.
	template<typename Ref>
	class FoundById {
	public:
		// good(ref) -> the element if the reference still answers to the id, else null; search() -> the element or null;
		// refer(element) -> its reference
		template<typename Good, typename Search, typename Refer>
		auto Find(const std::string& id, Good&& good, Search&& search, Refer&& refer) -> decltype(search()) {
			const auto at = kept.find(id);
			if (at != kept.end()) {
				if (auto* element = good(at->second)) return element;
				kept.erase(at);
			}
			auto* element = search();
			if (element != nullptr) kept.emplace(id, refer(element));
			return element;
		}
		void Clear() { kept.clear(); }
		size_t Size() const { return kept.size(); }

	private:
		std::unordered_map<std::string, Ref> kept;
	};

	// Markup an element was given and how the document writes it back. The two differ for anything with tags, so comparing the
	// document's text with the new one would set equal markup again. Text the document writes back unchanged is not kept.
	template<typename Ref>
	class GivenMarkup {
	public:
		// alive(ref) -> the element still stands
		template<typename Alive>
		bool Same(const void* element, const std::string& given, const std::string& written, Alive&& alive) const {
			const auto at = kept.find(element);
			return at != kept.end() && alive(at->second.ref) && at->second.given == given && at->second.written == written;
		}
		template<typename Alive>
		void Note(const void* element, Ref ref, const std::string& given, std::string written, Alive&& alive) {
			if (given == written) {
				kept.erase(element);
				return;
			}
			if (kept.size() >= limit) {
				for (auto at = kept.begin(); at != kept.end();) at = alive(at->second.ref) ? std::next(at) : kept.erase(at);
				limit = kept.size() * 2 + FEW;
			}
			kept.insert_or_assign(element, Entry{std::move(ref), given, std::move(written)});
		}
		void Clear() { kept.clear(); }
		size_t Size() const { return kept.size(); }

	private:
		static constexpr size_t FEW = 64;   // DESIGN: entries before the first look for elements that are gone
		struct Entry { Ref ref; std::string given, written; };
		std::unordered_map<const void*, Entry> kept;
		size_t limit = FEW;
	};
}
