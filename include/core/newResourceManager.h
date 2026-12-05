#include <core/base.h>
#include <core/guid.h>
#include <core/hash.h>
#include <core/heapVector.h>
#include <core/resourceId.h>
#include <core/resourceMetaData.h>

#include <cassert>
#include <functional>
#include <string>

namespace Typhoon {

template <class ResourceType, class IdType>
class ResourceManager final {
public:
	using ReleaseCallback = std::function<void(ResourceType& resource, std::string_view resName, int slotIndex)>;
	using ExecuteCallback = std::function<void(ResourceType& resource, std::string_view resName, std::string_view path)>;

	explicit ResourceManager(HeapAllocator& allocator)
	    : allocator { allocator }
	    , resources { allocator }
	    , slots { allocator } {
	}

	// Check if the resource with this name has already been registered. If so, associate a bundle with it
	[[nodiscard]] IdType addToBundle(std::string_view resourceName, GUID bundleGUID) {
		assert(! resourceName.empty());

		if (auto id = findByName(resourceName); id) {
			int bi = newBundle(bundleGUID);
			assert(bi >= 0);
			slots[id.index()].bundleMask |= (1u << bi);
			return id;
		}
		return {};
	}

	void addToBundle(IdType id, GUID bundleGUID) {
		assert(id.isValid());

		int bi = newBundle(bundleGUID);
		assert(bi >= 0);

		slots[id.index()].bundleMask |= (1u << bi);
	}

	[[nodiscard]] IdType createResource(std::string_view resourceName, std::string_view path, GUID bundleGUID, ResourceType&& resource) {
		assert(! resourceName.empty());

		uint32 bundleBit = 0;
		if (bundleGUID) {
			int bi = newBundle(bundleGUID);
			assert(bi >= 0);
			bundleBit = 1u << bi;
		}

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
			slots.back().bundleMask = 0;
			resources.emplace_back(std::move(resource));
		}

		slots[index] = {
			std::string { resourceName }, std::string { path }, slots[index].bundleMask | bundleBit, slots[index].generation, c_invalidSlot,
			hash32(resourceName),         resourceCount,
		};
		++resourceCount;
		return IdType::make(index, slots[index].generation);
	}

	void releaseResource(IdType id, const ReleaseCallback& cbk = {}) {
		releaseResource(id.index(), cbk);
	}

	[[nodiscard]] IdType findByName(std::string_view resourceName) const {
		uint32 nameHash = hash32(resourceName);
		for (uint32 i = 0; i < resources.size(); ++i) {
			const Slot& slot = slots[i];
			if (slot.nameHash == nameHash && slot.name == resourceName) {
				assert(slot.compactIndex >= 0);
				return IdType::make(i, slot.generation);
			}
		}
		return {};
	}

	bool deleteUnbundled(const ReleaseCallback& cbk = {}) {
		bool res = false;
		for (uint32 i = 0; i < resources.size(); ++i) {
			if (slots[i].compactIndex >= 0 && slots[i].bundleMask == 0) {
				releaseResource(i, cbk);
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

		uint32 bundleBit = (1 << bi);
		if (lastBundle == bi) {
			lastBundle = -1;
		}
		bundles[bi] = nullGUID;

		bool res = false;
		for (uint32 i = 0; i < resources.size(); ++i) {
			if (slots[i].bundleMask & bundleBit) {
				assert(slots[i].compactIndex >= 0);
				slots[i].bundleMask &= ~bundleBit;
				if (0 == slots[i].bundleMask) {
					releaseResource(i, cbk);
					res = true;
				}
			}
		}
		return res; // true if at least one resource has been deleted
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

	[[nodiscard]] bool checkId(IdType id) const {
		if (id.index() >= slots.size()) { // id.isValid() is handled by this check
			return false;
		}
		// Check generation
		const Slot& slot = slots[id.index()];
		return (slot.compactIndex >= 0 && slot.generation == id.generation());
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

	void forEach(const ExecuteCallback& cbk) {
		for (int i = 0; i < resourceCount; ++i) {
			int slotIdx = slotIndexOf(i); // TODO optimize out
			cbk(resources[slotIdx], slots[slotIdx].name, slots[slotIdx].path);
		}
	}

	[[nodiscard]] IdType indexToId(int index) const {
		assert(index >= 0 && index <= (int)resources.size());
		return IdType::make(index, slots[index].generation);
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

private:
	struct Slot {
		std::string name; // TODO 40 bytes, use another representation, null terminated or with count
		std::string path;
		uint32      bundleMask; // 1 bit per bundle, bit i is 1 if bundle[i] owns this resource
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
	HeapVector<ResourceType> resources;
	HeapVector<Slot>         slots;
	uint32                   freeHead = c_invalidSlot;
	int                      resourceCount = 0;
	GUID                     bundles[32] {};
	int                      lastBundle = -1;
};

} // namespace Typhoon
