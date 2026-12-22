/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What the HUD panels keep of the document. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only HUDKIT-KEPT

#include "../KT1Test.h"

#include "Game/KT1/Core/HudKit/Kept.h"

#include <memory>
#include <string>
#include <vector>

using namespace KT1::Core::HudKit;

namespace {
struct Node { std::string id; bool attached = true; };
using Ref = std::weak_ptr<Node>;
bool Alive(const Ref& r) { return !r.expired(); }
} // namespace

KT1_CASE("HUDKIT-KEPT-ID", "an element is searched once while it stands, a missing one every time") {
	std::vector<std::shared_ptr<Node>> document{std::make_shared<Node>(Node{"a"})};
	FoundById<Ref> found;
	int searches = 0;
	const auto find = [&](const std::string& id) -> Node* {
		return found.Find(id,
			[&](const Ref& r) -> Node* { const auto n = r.lock(); return n != nullptr && n->attached && n->id == id ? n.get() : nullptr; },
			[&]() -> Node* {
				++searches;
				for (const auto& n: document) if (n->attached && n->id == id) return n.get();
				return nullptr;
			},
			[&](Node* e) { for (const auto& n: document) if (n.get() == e) return Ref(n); return Ref(); });
	};
	KT1_CHECK(find("a") == document[0].get() && find("a") == document[0].get() && searches == 1);
	KT1_CHECK(find("b") == nullptr && find("b") == nullptr && searches == 3);   // not kept as missing
	document.push_back(std::make_shared<Node>(Node{"b"}));
	KT1_CHECK(find("b") == document[1].get());
	// replaced by a new element with the same id
	document[0] = std::make_shared<Node>(Node{"a"});
	KT1_CHECK(find("a") == document[0].get());
	// taken out of the document but still held by somebody
	const auto held = document[0];
	held->attached = false;
	KT1_CHECK(find("a") == nullptr);
	// renamed
	document[1]->id = "c";
	KT1_CHECK(find("b") == nullptr && find("c") == document[1].get());
}

KT1_CASE("HUDKIT-KEPT-MARKUP", "equal markup is known as equal although the document writes it differently") {
	GivenMarkup<Ref> given;
	auto e = std::make_shared<Node>(Node{"e"});
	const std::string in = "<img src=\"x\"/>7", out = "<img src=\"x\" />7";
	KT1_CHECK(!given.Same(e.get(), in, out, Alive));
	given.Note(e.get(), e, in, out, Alive);
	KT1_CHECK(given.Same(e.get(), in, out, Alive));
	KT1_CHECK(!given.Same(e.get(), "<img src=\"y\"/>7", out, Alive));     // other markup wanted
	KT1_CHECK(!given.Same(e.get(), in, "somebody else's", Alive));         // the element was changed meanwhile
	given.Note(e.get(), e, "plain", "plain", Alive);                       // the document's own text answers this one
	KT1_CHECK(given.Size() == 0 && !given.Same(e.get(), in, out, Alive));
	given.Note(e.get(), e, in, out, Alive);
	const void* place = e.get();
	e.reset();
	KT1_CHECK(!given.Same(place, in, out, Alive));                         // a new element at the old address is another one
	// elements that are gone do not pile up
	for (int i = 0; i < 1000; ++i) {
		const auto n = std::make_shared<Node>(Node{"n"});
		given.Note(&given + i, n, in, out, Alive);
	}
	KT1_CHECK(given.Size() <= 128);
}
