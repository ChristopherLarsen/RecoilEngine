/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: rules by name, case-insensitive (ASCII). Registry::Find is asked thousands of times a step by the per-unit
// passes, so a name is looked up in a table and nothing is allocated. Reading it from several threads is safe.
// The names are not copied: they must outlive the index. Its order is never walked, so it is no part of sync.

#ifndef KT1_CORE_REGISTRY_NAME_INDEX_H
#define KT1_CORE_REGISTRY_NAME_INDEX_H

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <unordered_map>

namespace KT1::Core::Registry {

template<typename T>
class NameIndex {
public:
	void Add(std::string_view name, T* value) { byName.emplace(name, value); }   // the first of one name stays
	T* Find(std::string_view name) const {
		const auto it = byName.find(name);
		return it != byName.end() ? it->second : nullptr;
	}
	void Clear() { byName.clear(); }

private:
	static constexpr char Fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
	struct Hash {
		size_t operator()(std::string_view s) const {   // DESIGN: the length and four letters tell the rules' names apart well enough
			if (s.empty()) return 0;
			size_t h = 0;
			for (const size_t i : {size_t(0), s.size() / 4, s.size() / 2, s.size() - 1}) h = h * 31 + static_cast<unsigned char>(Fold(s[i]));
			return h * 31 + s.size();
		}
	};
	struct Same {
		bool operator()(std::string_view a, std::string_view b) const {
			return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return Fold(x) == Fold(y); });
		}
	};
	std::unordered_map<std::string_view, T*, Hash, Same> byName;
};

} // namespace KT1::Core::Registry

#endif
