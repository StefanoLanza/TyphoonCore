#include <core/base.h>
#include <core/guid.h>
#include <core/heapVector.h>
#include <core/resourceId.h>

#include <functional>
#include <string>

namespace Typhoon {

struct ResourceMetaData {
	std::string_view name;
	std::string_view path;
};

template <class ResourceType, class IdType>
class ResourceManager {
public:
	using ReleaseCallback = std::function<void(ResourceType& resource, std::string_view resName)>;

	explicit ResourceManager(HeapAllocator& allocator)
	    : allocator { allocator }
	    , resources { allocator }
	    , slots { allocator } {
	}

	[[nodiscard]] IdType createResource(std::string_view name, GUID ownerGUID, ResourceType&& resource) {
		uint32 index = 0;
		if (freeHead != c_invalidSlot) {
			index = freeHead;
			freeHead = slots[index].nextFree;
		}
		else {
			index = (uint32)slots.size();
			slots.emplace_back();
			slots.back().generation = 0;
			resources.emplace_back();
		}

		resources[index] = std::move(resource);
		slots[index] = {
			std::string { name }, "", ownerGUID, slots[index].generation, c_invalidSlot, resourceCount,
		};
		++resourceCount;
		return IdType::make(index, slots[index].generation);
	}

	void releaseResource(IdType id, const ReleaseCallback& cbk = {}) {
		releaseResource(id.index(), cbk);
	}

	[[nodiscard]] IdType findByName(std::string_view name) const {
		for (uint32 i = 0; i < resources.size(); ++i) {
			const Slot& slot = slots[i];
			if (slot.compactIndex >= 0 && slot.name == name) {
				return IdType::make(i, slot.generation);
			}
		}
		return {};
	}

	void removeResourcesOwnedBy(GUID ownerGUID, ReleaseCallback&& cbk = {}) {
		for (uint32 i = 0; i < resources.size(); ++i) {
			if (slots[i].compactIndex >= 0 && slots[i].ownerGUID == ownerGUID) {
				releaseResource(i, cbk);
			}
		}
	}

	[[nodiscard]] const ResourceType& getResource(IdType id) const {
		return resources[id.index()];
	}

	[[nodiscard]] ResourceType& getResourceAt(int index) {
		return resources[rawIndexOf(index)];
	}

	[[nodiscard]] ResourceMetaData getMetadataAt(int index) {
		index = rawIndexOf(index);
		return { slots[index].name, slots[index].path };
	}

	[[nodiscard]] int getCompactIndex(IdType id) const {
		return slots[id.index()].compactIndex;
	}

private:
	struct Slot {
		std::string name;
		std::string path;
		GUID        ownerGUID;
		uint32      generation;
		uint32      nextFree;
		int         compactIndex;
	};

	static constexpr uint32 c_invalidSlot = ~0u;

	void releaseResource(uint32 index, const ReleaseCallback& cbk = {}) {
		if (cbk) {
			cbk(resources[index], slots[index].name);
		}

		Slot& slot = slots[index];
		slot.name.clear();
		slot.ownerGUID = nullGUID;
		slot.generation = IdType::nextGeneration(slot.generation);
		slot.nextFree = freeHead;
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

	// Returns null if the id is invalid, stale or refers to a deleted effect.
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

	// Maps the n-th alive resource to its raw slot index.
	[[nodiscard]] uint32 rawIndexOf(int aliveIndex) const {
		assert(aliveIndex < resourceCount);
		for (uint32 i = 0; i < resources.size(); ++i) {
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

public:
	HeapAllocator&           allocator;
	HeapVector<ResourceType> resources;
	HeapVector<Slot>         slots;
	uint32                   freeHead = c_invalidSlot;
	int                      resourceCount = 0;
};

} // namespace Typhoon
