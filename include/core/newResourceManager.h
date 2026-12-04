#include <core/base.h>
#include <core/guid.h>
#include <core/hash.h>
#include <core/heapVector.h>
#include <core/resourceMetaData.h>

#include <core/resourceId.h>

#include <cassert>
#include <functional>
#include <string>

namespace Typhoon {

template <class ResourceType, class IdType>
class ResourceManager final {
public:
	using ReleaseCallback = std::function<void(ResourceType& resource, std::string_view resName, int slotIndex)>;

	explicit ResourceManager(HeapAllocator& allocator)
	    : allocator { allocator }
	    , resources { allocator }
	    , slots { allocator } {
	}

	// Check if the resource with this name has already been registered
	[[nodiscard]] IdType findResource(std::string_view name, GUID bundleGUID) {
		assert(! name.empty());

		int bi = newBundle(bundleGUID);
		assert(bi >= 0);

		if (auto id = findByName(name); id) {
			slots[id.index()].bundleMask |= (1u << bi);
			return id;
		}
		return {};
	}

	[[nodiscard]] IdType createResource(std::string_view name, std::string_view path, GUID ownerGUID, ResourceType&& resource) {
		assert(! name.empty());

		int bi = newBundle(ownerGUID);
		assert(bi >= 0);
		uint32 bundleBit = 1u << bi;

		uint32 index = 0;
		if (freeHead != c_invalidSlot) {
			index = freeHead;
			freeHead = slots[index].nextFree;
			resources[index] = std::move(resource);
		}
		else {
			index = (uint32)slots.size();
			slots.emplace_back();
			slots.back().generation = 0;
			resources.emplace_back(std::move(resource));
		}

		slots[index] = {
			std::string { name }, std::string { path }, slots[index].bundleMask | bundleBit, slots[index].generation, c_invalidSlot,
			hash32(name),         resourceCount,
		};
		++resourceCount;
		return IdType::make(index, slots[index].generation);
	}

	void releaseResource(IdType id, const ReleaseCallback& cbk = {}) {
		releaseResource(id.index(), cbk);
	}

	[[nodiscard]] IdType findByName(std::string_view name) const {
		uint32 nameHash = hash32(name);
		for (uint32 i = 0; i < resources.size(); ++i) {
			const Slot& slot = slots[i];
			if (slot.nameHash == nameHash && slot.name == name) {
				assert(slot.compactIndex >= 0);
				return IdType::make(i, slot.generation);
			}
		}
		return {};
	}

	void removeResourcesOwnedBy(GUID ownerGUID, ReleaseCallback&& cbk = {}) {
		int bi = findBundle(ownerGUID);
		if (bi < 0) {
			return; // bundle was not registered
		}

		uint32 bundleBit = (1 << bi);
		if (lastBundle == bi) {
			lastBundle = -1;
		}
		bundles[bi] = nullGUID;

		for (uint32 i = 0; i < resources.size(); ++i) {
			if (slots[i].bundleMask & bundleBit) {
				slots[i].bundleMask &= ~bundleBit;
				if (0 == slots[i].bundleMask) {
					releaseResource(i, cbk);
				}
			}
		}
	}

	[[nodiscard]] const ResourceType* tryGetResource(IdType id) const {
		if (! id) {
			return nullptr;
		}
#if _DEBUG
		// Check generation
		const Slot& slot = slots[id.index()];
		if (slot.compactIndex < 0 || slot.generation != id.generation()) {
			return nullptr;
		}
#endif
		return &resources[id.index()];
	}

	[[nodiscard]] const ResourceType& getResource(IdType id) const {
		return resources[id.index()];
	}

	[[nodiscard]] ResourceType& getResource(IdType id) {
		return resources[id.index()];
	}

	[[nodiscard]] ResourceType& getResourceAt(int index) {
		return resources[slotIndexOf(index)];
	}

	[[nodiscard]] ResourceMetaData getMetadata(IdType id) {
		return { slots[id.index()].name, slots[id.index()].path };
	}

	[[nodiscard]] ResourceMetaData getMetadataAt(int index) {
		index = slotIndexOf(index);
		return { slots[index].name, slots[index].path };
	}

	[[nodiscard]] int getCompactIndex(IdType id) const {
		return slots[id.index()].compactIndex;
	}

private:
	struct Slot {
		std::string name; // TODO 40 bytes, use another representation, null terminated or with count
		std::string path;
		uint32      bundleMask; // 1 bit per bundle, bit i is set if bundle[i] owns this resource
		uint32      generation;
		uint32      nextFree;
		uint32      nameHash;
		int32       compactIndex;
	};

	static constexpr uint32 c_invalidSlot = ~0u;

	void releaseResource(uint32 index, const ReleaseCallback& cbk = {}) {
		if (cbk) {
			cbk(resources[index], slots[index].name, index);
		}

		Slot& slot = slots[index];
		slot.name.clear();
		slot.path.clear();
		slot.bundleMask = 0;
		slot.generation = IdType::nextGeneration(slot.generation);
		slot.nextFree = freeHead;
		slot.nameHash = 0;
		freeHead = index;
		int removed = slot.compactIndex;
		for (auto& r : slots) {
			if (r.compactIndex > removed) {
				--r.compactIndex;
			}
		}
		assert(resourceCount > 0);
		--resourceCount;
		slot.compactIndex = -1;
	}

	// Returns null if the id is invalid, stale or refers to a deleted resource
	[[nodiscard]] Slot* resolve(IdType id) {
		if (! id.isValid()) {
			return nullptr;
		}
		uint32 index = id.index();
		if (index >= resources.size()) {
			return nullptr;
		}
		Slot& slot = slots[index];
		if (slot.compactIndex < 0 || slot.generation != id.generation()) {
			return nullptr;
		}
		return &slot;
	}

	// Maps the n-th alive resource to its slot index.
	[[nodiscard]] uint32 slotIndexOf(int aliveIndex) const {
		assert(aliveIndex < resourceCount);
		for (uint32 i = 0; i < slots.size(); ++i) {
			if (slots[i].compactIndex >= 0) {
				if (aliveIndex == 0) {
					return i;
				}
				--aliveIndex;
			}
		}
		assert(false);
		return ~0u;
	}

	int findBundle(GUID guid) {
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

	int newBundle(GUID guid) {
		if (lastBundle >= 0 && bundles[lastBundle] == guid) { // accelerate search
			return lastBundle;
		}
		for (int i = 0; i < std::size(bundles); ++i) {
			if (bundles[i].isNull()) {
				bundles[i] = guid;
				lastBundle = i;
				return i;
			}
		}
		assert(false);
		return -1;
	}

public:
	HeapAllocator&           allocator;
	HeapVector<ResourceType> resources;
	HeapVector<Slot>         slots;
	uint32                   freeHead = c_invalidSlot;
	int                      resourceCount = 0;
	GUID                     bundles[32] {};
	int                      lastBundle = -1;
};

} // namespace Typhoon
