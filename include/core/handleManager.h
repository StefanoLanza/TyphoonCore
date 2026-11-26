#pragma once

#include "handle.h"
#include <core/heapVector.h>
#include <cstddef>
#include <limits>

namespace Typhoon {

class HandleAllocator final {
public:
	explicit HandleAllocator(HeapAllocator& allocator, size_t reservedCapacity = 0);

	Handle acquire();
	void   release(Handle handle);
	bool   isValid(Handle handle) const;
	void   releaseAll();

private:
	static constexpr uint32_t indexMask = 0x00FFFFFFu;
	static constexpr uint32_t allocatedMarker = indexMask; // stored in Entry::next
	static constexpr uint32_t endOfList = indexMask - 1;   // free list terminator

	static uint32_t nextGeneration(uint32_t generation) {
		return (generation % 255) + 1; // cycles 1..255, 0 stays reserved for null
	}

	struct Entry {
		uint32_t next : 24;
		uint32_t generation : 8;
	};
	static_assert(sizeof(Entry) == sizeof(uint32_t));

	HeapVector<Entry> entries;
	uint32_t          freeListHead;
};

class DenseIndexMap final {
public:
	using Index = uint32_t;

	explicit DenseIndexMap(HeapAllocator& allocator, size_t reservedCapacity = 0);

	Index           insert(Handle handle);
	Index           remove(Handle handle);
	Index           getIndex(Handle handle) const;
	Handle          getHandle(Index index) const;
	size_t          size() const;
	bool            empty() const;
	void            clear();
	const uint32_t* getSparseToDenseTable() const;

private:
	static constexpr Index invalidIndex = std::numeric_limits<Index>::max();

	void ensureSparseCapacity(uint32_t handleIndex);

	// Handle index -> dense index.
	HeapVector<Index> sparseToDense;
	// Dense index -> complete Handle.
	HeapVector<uint32_t> denseToSparse;
};

} // namespace Typhoon
