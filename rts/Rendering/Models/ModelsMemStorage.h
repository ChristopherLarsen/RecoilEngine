#pragma once

#include <memory>
#include <vector>

#include "ModelsMemStorageDefs.h"
#include "ModelsLock.h"
#include "Game/KT1/Core/DrawHost/KeepChange.h" // KT1 hook: uniforms of still objects
#include "System/Transform.hpp"
#include "System/MemPoolTypes.h"
#include "System/FreeListMap.h"
#include "System/UnorderedMap.hpp"
#include "System/TypeToStr.h"
#include "System/Threading/SpringThreading.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Objects/SolidObjectDef.h"
#include "Rendering/Common/UpdateList.h"

class TransformsMemStorage {
public:
	using MyType = Transform;
	using EqualCmpFunctor = bool(*)(const MyType&, const MyType&);
public:
	explicit TransformsMemStorage();
	void Reset();

	size_t Allocate(size_t numElems);
	bool onlyChanged = false; // KT1 hook: KT1TransformsOnChange, set per drawn frame

	void Free(size_t firstElem, size_t numElems, const MyType* T0 = nullptr);

	const auto& GetData() const { return storage.GetData(); }
	const auto  GetSize() const { return storage.GetSize(); }

	template<typename MyTypeLike = MyType> // to force universal references
	bool UpdateIfChanged(std::size_t idx, MyTypeLike&& newValue, EqualCmpFunctor eqCmp) {
		auto lock = CModelsLock::GetScopedLock();

		using DT = StablePosAllocator<MyType>;
		const auto& curValue = const_cast<const DT&>(storage)[idx];
		if (eqCmp(curValue, newValue))
			return false;

		updateList.SetUpdate(idx);
		auto& mutValue = const_cast<DT&>(storage)[idx];
		mutValue = newValue;

		assert(updateList.Size() == storage.GetSize());

		return true;
	}

	template<typename MyTypeLike = MyType> // to force universal references
	void UpdateForced(std::size_t idx, MyTypeLike&& newValue) {
		auto lock = CModelsLock::GetScopedLock();

		updateList.SetUpdate(idx);
		auto& mutValue = storage[idx];
		mutValue = newValue;

		assert(updateList.Size() == storage.GetSize());
	}

	const MyType& operator[](std::size_t idx) const;

	const auto& GetUpdateList() const { return updateList; }
	      auto& GetUpdateList()       { return updateList; }
private:
	StablePosAllocator<MyType> storage;
	UpdateList updateList;
private:
	static constexpr int INIT_NUM_ELEMS = 1 << 16u;
public:
	static constexpr auto INVALID_INDEX = StablePosAllocator<MyType>::INVALID_INDEX;
};

extern TransformsMemStorage transformsMemStorage;


////////////////////////////////////////////////////////////////////

class ScopedTransformMemAlloc {
public:
	ScopedTransformMemAlloc() : ScopedTransformMemAlloc(0u) {};
	ScopedTransformMemAlloc(std::size_t numElems_)
		: numElems{numElems_}
	{
		firstElem = transformsMemStorage.Allocate(numElems);
	}

	ScopedTransformMemAlloc(const ScopedTransformMemAlloc&) = delete;
	ScopedTransformMemAlloc(ScopedTransformMemAlloc&& smma) noexcept { *this = std::move(smma); }

	~ScopedTransformMemAlloc() {
		if (firstElem == TransformsMemStorage::INVALID_INDEX)
			return;

		transformsMemStorage.Free(firstElem, numElems, &Transform::Zero());
	}

	bool Valid() const { return firstElem != TransformsMemStorage::INVALID_INDEX;	}
	std::size_t GetOffset(bool assertInvalid = true) const {
		if (assertInvalid)
			assert(Valid());

		return firstElem;
	}

	ScopedTransformMemAlloc& operator= (const ScopedTransformMemAlloc&) = delete;
	ScopedTransformMemAlloc& operator= (ScopedTransformMemAlloc&& smma) noexcept {
		//swap to prevent dealloc on dying object, yet enable destructor to do its thing on valid object
		std::swap(firstElem, smma.firstElem);
		std::swap(numElems , smma.numElems );

		return *this;
	}

	const auto& operator[](std::size_t offset) const {
		assert(firstElem != TransformsMemStorage::INVALID_INDEX);
		assert(offset >= 0 && offset < numElems);

		return transformsMemStorage[firstElem + offset];
	}

	template<typename MyTypeLike = TransformsMemStorage::MyType> // to force universal references
	bool UpdateIfChanged(std::size_t offset, MyTypeLike&& newValue) {
		// KT1 hook: exact compare (bug 6, still units vibrating). equals() allows 1e-4 of the value's size, about 0.2
		// elmo at x = 2000: a unit creeping to a stop then left its prev and curr slots on two different stale values,
		// and every draw frame mid-step showed it between them. Exact: a still object's slots converge to one value.
		static const auto EqCmp = [](const TransformsMemStorage::MyType& lhs, const TransformsMemStorage::MyType& rhs) {
			return lhs.r.x == rhs.r.x && lhs.r.y == rhs.r.y && lhs.r.z == rhs.r.z && lhs.r.r == rhs.r.r &&
				lhs.t.same(rhs.t) && lhs.s == rhs.s;
		};

		assert(firstElem != TransformsMemStorage::INVALID_INDEX);
		assert(offset >= 0 && offset < numElems);

		return transformsMemStorage.UpdateIfChanged(firstElem + offset, std::forward<MyTypeLike>(newValue), EqCmp);
	}

	// KT1 hook: a piece that a script touched but left where it was is not sent again
	template<typename MyTypeLike = TransformsMemStorage::MyType>
	void UpdatePiece(std::size_t offset, MyTypeLike&& newValue) {
		if (transformsMemStorage.onlyChanged)
			UpdateIfChanged(offset, std::forward<MyTypeLike>(newValue));
		else
			UpdateForced(offset, std::forward<MyTypeLike>(newValue));
	}

	template<typename MyTypeLike = TransformsMemStorage::MyType> // to force universal references
	void UpdateForced(std::size_t offset, MyTypeLike&& newValue) {
		assert(firstElem != TransformsMemStorage::INVALID_INDEX);
		assert(offset >= 0 && offset < numElems);

		transformsMemStorage.UpdateForced(firstElem + offset, std::forward<MyTypeLike>(newValue));
	}
public:
	static const ScopedTransformMemAlloc& Dummy() {
		static ScopedTransformMemAlloc dummy;

		return dummy;
	};
private:
	std::size_t firstElem = TransformsMemStorage::INVALID_INDEX;
	std::size_t numElems  = 0u;
};

////////////////////////////////////////////////////////////////////

class CWorldObject;
class ModelUniformsStorage {
private:
	using MyType = ModelUniformData;
public:
	void Init();
	void Kill();
public:
	size_t AddObject(const CWorldObject* o);
	size_t GetObjOffset(const CWorldObject* o);
	size_t GetObjOffset(const CWorldObject* o) const;
	const MyType& GetObjUniformsArray(const CWorldObject* o) const;
	MyType& GetObjUniformsArray(const CWorldObject* o);
	void   DelObject(const CWorldObject* o);
	// KT1 hook: a slot of no object (a gone feature that is still drawn); the caller gives it back
	size_t AddSlot(MyType data); // by value: the data may lie in this storage, which can move as it grows
	void   DelSlot(size_t idx);

	// KT1 hook: uniforms of still objects. `change` edits a copy, which is kept and uploaded only when it differs
	bool onlyChanged = true; // KT1UniformsOnChange, set per drawn frame
	template<typename Change>
	void ChangeObjUniforms(const CWorldObject* o, Change&& change) {
		const size_t offset = GetObjOffset(o);
		KT1::KeepChange(storage[offset], onlyChanged, change, [&] { updateList.SetUpdate(offset); });
	}

	size_t AddObject(const SolidObjectDef* o) { return INVALID_INDEX; }
	size_t GetObjOffset(const SolidObjectDef* o) { return INVALID_INDEX; }
	const MyType& GetObjUniformsArray(const SolidObjectDef* o) const { return dummy; }
	MyType& GetObjUniformsArray(const SolidObjectDef* o) { return dummy; }
	void   DelObject(const SolidObjectDef* o) {}

	size_t AddObject(const S3DModel* o) { return INVALID_INDEX; }
	size_t GetObjOffset(const S3DModel* o) { return INVALID_INDEX; }
	const MyType& GetObjUniformsArray(const S3DModel* o) const { return dummy; }
	MyType& GetObjUniformsArray(const S3DModel* o) { return dummy; }
	void   DelObject(const S3DModel* o) {}

	auto GetSize() const { return storage.GetData().size(); }
	const auto& GetData() const { return storage.GetData(); }

	const auto& GetUpdateList() const { return updateList; }
	      auto& GetUpdateList()       { return updateList; }
private:
	UpdateList updateList;
public:
	static constexpr size_t INVALID_INDEX = 0;
private:
	inline static MyType dummy = {};

	spring::unordered_map<CWorldObject*, size_t> objectsMap;
	spring::FreeListMap<MyType> storage;
};

extern ModelUniformsStorage modelUniformsStorage;
