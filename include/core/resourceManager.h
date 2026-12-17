#pragma once

#include <core/base.h>
#include <core/guid.h>
#include <core/hash.h>
#include <core/heapVector.h>
#include <core/resourceId.h>
#include <core/resourceMetaData.h>
#include <core/string.h>
#include <core/uncopyable.h>

#include <cassert>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace Typhoon {

// Storage layout:
//  - idTable is sparse and indexed by id.index(). It holds the generation, the compact index and the free list link.
//  - resources (hot) and slots (cold) are always compact and share the same indices (the "compact index").
//    Deleting swaps the last element into the freed position, so compact indices are not stable, ids are.
template <class ResourceType, class IdType>
class ResourceManager final : Uncopyable {
public:
	// index is the compact index of the resource being released (valid until the callback returns).
	// The last resource is moved into this position right after the callback.
	using ReleaseCallback = std::function<void(ResourceType& resource, std::string_view resName, int index)>;
	using ExecuteCallback = std::function<void(ResourceType& resource, std::string_view resName, std::string_view path)>;

	explicit ResourceManager(HeapAllocator& allocator)
	    : allocator { allocator }
	    , idTable { allocator }
	    , resources { allocator }
	    , slots { allocator } {
	}

	~ResourceManager() {
		for (Slot& slot : slots) {
			slot.name.destroy(allocator);
			slot.path.destroy(allocator);
		}
	}

	int count() const {
		return (int)resources.size();
	}

	void addToBundle(IdType id, GUID bundleGUID) {
		assert(checkId(id));

		int bi = newBundle(bundleGUID);
		assert(bi >= 0);

		slots[idTable[id.index()].compactIdx].bundleMask |= (1u << bi);
	}

	[[nodiscard]] IdType createResource(std::string_view resourceName, std::string_view path, GUID bundleGUID, ResourceType&& resource) {
		assert(! resourceName.empty());

		uint32 bundleBit = 0;
		if (bundleGUID) {
			int bi = newBundle(bundleGUID);
			assert(bi >= 0);
			bundleBit = 1u << bi;
		}

		uint32 idx = 0;
		if (freeHead != c_invalidIndex) {
			idx = freeHead;
			freeHead = idTable[idx].nextFree;
		}
		else {
			idx = (uint32)idTable.size();
			idTable.emplace_back();
		}

		IdEntry& entry = idTable[idx];
		entry.compactIdx = (int32)resources.size();
		entry.nextFree = c_invalidIndex;

		resources.emplace_back(std::move(resource));
		slots.push_back({
		    String { resourceName, allocator },
		    String { path, allocator },
		    bundleBit,
		    hash32(resourceName),
		    idx,
		});
		return IdType::make(idx, entry.generation);
	}

	void releaseResource(IdType id, const ReleaseCallback& cbk = {}) {
		if (checkId(id)) {
			releaseAt((uint32)idTable[id.index()].compactIdx, cbk);
		}
	}

	[[nodiscard]] IdType findByName(std::string_view resourceName) const {
		uint32 nameHash = hash32(resourceName);
		for (uint32 i = 0; i < slots.size(); ++i) {
			const Slot& slot = slots[i];
			if (slot.nameHash == nameHash && slot.name == resourceName) {
				return IdType::make(slot.idIndex, idTable[slot.idIndex].generation);
			}
		}
		return {};
	}

	bool deleteUnbundled(const ReleaseCallback& cbk = {}) {
		bool res = false;
		// Backwards: releasing moves the last (already visited) resource into the freed position
		for (int i = (int)slots.size() - 1; i >= 0; --i) {
			if (slots[i].bundleMask == 0) {
				releaseAt((uint32)i, cbk);
				res = true;
			}
		}
		return res; // true if at least one resource has been deleted
	}

	bool deleteBundle(GUID bundleGUID, const ReleaseCallback& cbk = {}) {
		int bi = findBundle(bundleGUID);
		if (bi < 0) {
			return false; // bundle was not registered
		}

		uint32 bundleBit = (1u << bi);
		if (lastBundle == bi) {
			lastBundle = -1;
		}
		bundles[bi] = nullGUID;

		bool res = false;
		// Backwards: releasing moves the last (already visited) resource into the freed position
		for (int i = (int)slots.size() - 1; i >= 0; --i) {
			if (slots[i].bundleMask & bundleBit) {
				slots[i].bundleMask &= ~bundleBit;
				if (0 == slots[i].bundleMask) {
					releaseAt((uint32)i, cbk);
					res = true;
				}
			}
		}
		return res; // true if at least one resource has been deleted
	}

	[[nodiscard]] const ResourceType* tryGetResource(IdType id) const {
		if (! checkId(id)) {
			return nullptr;
		}
		return &resources[idTable[id.index()].compactIdx];
	}

	[[nodiscard]] bool checkId(IdType id) const {
		if (id.index() >= idTable.size()) { // id.isValid() is handled by this check
			return false;
		}
		// Check generation
		auto& entry = idTable[id.index()];
		return (entry.compactIdx >= 0 && entry.generation == id.generation());
	}

	[[nodiscard]] const ResourceType& getResource(IdType id) const {
		assert(checkId(id));
		return resources[idTable[id.index()].compactIdx];
	}

	[[nodiscard]] ResourceType& getResource(IdType id) {
		assert(checkId(id));
		return resources[idTable[id.index()].compactIdx];
	}

	[[nodiscard]] ResourceType& getResourceAt(int index) {
		return resources[index];
	}

	[[nodiscard]] ResourceMetaData getMetadata(IdType id) {
		assert(checkId(id));
		return getMetadataAt(idTable[id.index()].compactIdx);
	}

	[[nodiscard]] ResourceMetaData getMetadataAt(int index) {
		return { slots[index].name.sv(), slots[index].path.sv() };
	}

	[[nodiscard]] int getCompactIndex(IdType id) const {
		assert(checkId(id));
		return idTable[id.index()].compactIdx;
	}

	// Deleting resources inside the callback is not supported (use a reverse loop over compact indices instead).
	void forEach(const ExecuteCallback& cbk) {
		for (uint32 i = 0; i < resources.size(); ++i) {
			cbk(resources[i], slots[i].name.sv(), slots[i].path.sv());
		}
	}

	// Maps a compact index to its id
	[[nodiscard]] IdType indexToId(int index) const {
		assert(index >= 0 && index < (int)slots.size());
		uint32 idx = slots[index].idIndex;
		return IdType::make(idx, idTable[idx].generation);
	}

private:
	static constexpr uint32 c_invalidIndex = ~0u;

	struct IdEntry { // sparse, indexed by id.index()
		uint32 generation = 0;
		int32  compactIdx = -1; // < 0 means dead
		uint32 nextFree = c_invalidIndex;
	};

	struct Slot { // cold data, compact
		String name;
		String path;
		uint32 bundleMask; // 1 bit per bundle, bit i is 1 if bundle[i] owns this resource
		uint32 nameHash;
		uint32 idIndex; // index into idTable
	};

	void releaseAt(uint32 compact, const ReleaseCallback& cbk) {
		if (cbk) {
			cbk(resources[compact], slots[compact].name.sv(), (int)compact);
		}

		uint32 idx = slots[compact].idIndex;
		uint32 last = (uint32)resources.size() - 1;
		if (compact != last) {
			resources[compact] = std::move(resources[last]);
			slots[compact] = std::move(slots[last]);
			idTable[slots[compact].idIndex].compactIdx = (int32)compact;
		}
		resources.pop_back();
		slots.back().name.destroy(allocator);
		slots.back().path.destroy(allocator);
		slots.pop_back();

		IdEntry& entry = idTable[idx];
		entry.compactIdx = -1;
		entry.generation = IdType::nextGeneration(entry.generation);
		entry.nextFree = freeHead;
		freeHead = idx;
	}

	[[nodiscard]] int findBundle(GUID guid) {
		if (lastBundle >= 0 && bundles[lastBundle] == guid) { // accelerate search
			return lastBundle;
		}
		for (int i = 0; i < std::size(bundles); ++i) {
			if (bundles[i] == guid) {
				lastBundle = i;
				return i;
			}
		}
		return -1;
	}

	[[nodiscard]] int newBundle(GUID guid) {
		assert(guid.isValid());

		if (lastBundle >= 0 && bundles[lastBundle] == guid) { // accelerate search
			return lastBundle;
		}
		int freeIdx = -1;
		for (int i = 0; i < std::size(bundles); ++i) {
			if (bundles[i] == guid) {
				lastBundle = i;
				return i;
			}
			if (freeIdx == -1 && bundles[i].isNull()) {
				freeIdx = i;
			}
		}
		assert(freeIdx >= 0 && "Maximum 32 resource bundles are supported");
		bundles[freeIdx] = guid;
		lastBundle = freeIdx;
		return freeIdx;
	}

public:
	HeapAllocator&           allocator;
	HeapVector<IdEntry>      idTable;   // sparse
	HeapVector<ResourceType> resources; // hot, compact
	HeapVector<Slot>         slots;     // cold, compact, same size as resources
	uint32                   freeHead = c_invalidIndex;
	GUID                     bundles[32] {};
	int                      lastBundle = -1;
};

} // namespace Typhoon
