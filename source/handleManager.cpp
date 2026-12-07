#include <core/handleManager.h>
#include <cassert>

namespace Typhoon {

HandleAllocator::HandleAllocator(HeapAllocator& allocator, size_t reservedCapacity)
    : entries { allocator }
    , freeListHead { endOfList } {
	entries.reserve(reservedCapacity);
}

Handle HandleAllocator::acquire() {
	if (freeListHead != endOfList) {
		uint32_t index = freeListHead;
		Entry&   entry = entries[index];
		freeListHead = entry.next;
		entry.next = allocatedMarker;
		return Handle(index, entry.generation);
	}

	uint32_t index = static_cast<uint32_t>(entries.size());
	// 24 bits are available for the index.
	assert(index < endOfList);
	entries.push_back({
	    allocatedMarker, // nextFree: allocated
	    1                // generation
	});

	return Handle { index, 1 };
}

void HandleAllocator::release(Handle handle) {
	assert(isValid(handle));

	Entry& entry = entries[handle.index];
	// Advance generation so previously issued handles become stale
	entry.generation = nextGeneration(entry.generation);
	// Put this entry at the head of the free list
	entry.next = freeListHead;
	freeListHead = handle.index;
}

bool HandleAllocator::isValid(Handle handle) const {
	if (handle.index >= entries.size()) {
		return false;
	}
	const Entry& entry = entries[handle.index];
	// Note: a null handle has generation == 0, which always fails the next check since entry.generation >= 1
	return entry.next == allocatedMarker && entry.generation == handle.generation;
}

void HandleAllocator::releaseAll() {
#if 1
	freeListHead = endOfList;
	for (uint32_t i = static_cast<uint32_t>(entries.size()); i-- > 0;) {
		Entry& entry = entries[i];
		if (entry.next == allocatedMarker) {
			entry.generation = nextGeneration(entry.generation); // invalidate outstanding handles
		}
		entry.next = freeListHead;
		freeListHead = i;
	}
#else
	entries.clear();
	freeListHead = invalidIndex;
#endif
}

DenseIndexMap::DenseIndexMap(HeapAllocator& allocator, size_t reservedCapacity)
    : sparseToDense { allocator }
    , denseToSparse { allocator } {
	sparseToDense.reserve(reservedCapacity);
	denseToSparse.reserve(reservedCapacity);
}

DenseIndexMap::Index DenseIndexMap::insert(Handle handle) {
	assert(handle.isValid());

	const Index denseIndex = static_cast<Index>(denseToSparse.size());

	ensureSparseCapacity(handle.index);

	sparseToDense[handle.index] = denseIndex;

	denseToSparse.push_back(handle.get());

	return denseIndex;
}

DenseIndexMap::Index DenseIndexMap::remove(Handle handle) {
	const Index denseIndex = sparseToDense[handle.index];
	const Index last = static_cast<Index>(denseToSparse.size() - 1);
	if (denseIndex != last) {
		const Handle movedHandle = Handle(denseToSparse[last]);
		denseToSparse[denseIndex] = denseToSparse[last];
		sparseToDense[movedHandle.index] = denseIndex;
	}
	denseToSparse.pop_back();
	sparseToDense[handle.index] = invalidIndex;
	return denseIndex;
}

DenseIndexMap::Index DenseIndexMap::getIndex(Handle handle) const {
	return sparseToDense[handle.index];
}

Handle DenseIndexMap::getHandle(DenseIndexMap::Index index) const {
	assert(index < denseToSparse.size());
	return Handle(denseToSparse[index]);
}

size_t DenseIndexMap::size() const {
	return denseToSparse.size();
}

bool DenseIndexMap::empty() const {
	return denseToSparse.empty();
}

void DenseIndexMap::clear() {
	sparseToDense.clear();
	denseToSparse.clear();
}

const uint32_t* DenseIndexMap::getSparseToDenseTable() const {
	return sparseToDense.data();
}

void DenseIndexMap::ensureSparseCapacity(uint32_t handleIndex) {
	if (handleIndex < sparseToDense.size()) {
		return;
	}
	sparseToDense.resize(static_cast<size_t>(handleIndex) + 1, invalidIndex);
}

} // namespace Typhoon
