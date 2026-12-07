#include <core/poolAllocator.h>

#include <core/allocator.h>
#include <core/ptrUtil.h>

#include <cassert>
#include <cstdint>

namespace Typhoon {

#if _DEBUG
constexpr unsigned char poisonByte = 0xDD;
#endif

BasePoolAllocator::BasePoolAllocator(Allocator& backingAllocator, size_t maxElements, size_t elementSize, size_t alignment)
    : backingAllocator(nullptr)
    , maxElements(0)
    , elementSize(elementSize)
    , alignment(alignment)
    , buffer { nullptr }
    , freeHead { invalidIndex } {
	allocateBackingMemory(backingAllocator, maxElements);
}

BasePoolAllocator::~BasePoolAllocator() {
#ifndef NDEBUG
	debug();
#endif
	if (backingAllocator) {
		backingAllocator->free(buffer, maxElements * elementSize);
	}
}

void BasePoolAllocator::allocateBackingMemory(Allocator& allocator, size_t count) {
	assert(! backingAllocator && "backing memory already allocated");
	assert(count > 0);
	assert(count < invalidIndex);
	assert(alignment >= alignof(FreeSlot));
	assert(elementSize % alignof(FreeSlot) == 0);

	void* memory = allocator.alloc(count * elementSize, alignment);
	if (! memory) {
		return;
	}

	buffer = memory;
	backingAllocator = &allocator;
	maxElements = count;
	freeHead = invalidIndex;
#ifndef NDEBUG
	epoch = allocator.getEpoch();
#endif
	initFreeList();
}

void* BasePoolAllocator::alloc() {
#ifndef NDEBUG
	debug();
#endif
	if (freeHead == invalidIndex) {
		return nullptr;
	}
	char* slot = slotAt(freeHead);
	std::memcpy(&freeHead, slot, sizeof(freeHead));
	return slot;
}

void BasePoolAllocator::free(void* ptr) {
#ifndef NDEBUG
	debug();
#endif
	uintptr_t address = reinterpret_cast<uintptr_t>(ptr);
	uintptr_t begin = reinterpret_cast<uintptr_t>(buffer);
	assert(address >= begin);
	uintptr_t offset = address - begin;
	assert(offset < maxElements * elementSize);
	assert(offset % elementSize == 0);
	FreeSlot index = static_cast<FreeSlot>(offset / elementSize);
	std::memcpy(ptr, &freeHead, sizeof(freeHead));
	freeHead = index;
}

void BasePoolAllocator::clear() {
#ifndef NDEBUG
	debug();
#endif
	initFreeList();
}

size_t BasePoolAllocator::getCapacity() const {
	return maxElements;
}

char* BasePoolAllocator::slotAt(FreeSlot index) const {
	return static_cast<char*>(buffer) + static_cast<size_t>(index) * elementSize;
}

void BasePoolAllocator::initFreeList() {
	if (! buffer || maxElements == 0) {
		freeHead = invalidIndex;
		return;
	}

	assert(elementSize >= sizeof(FreeSlot));

	freeHead = 0;
	char* slot = static_cast<char*>(buffer);
	for (FreeSlot i = 0; i < maxElements; ++i) {
		FreeSlot next = (i + 1 < maxElements) ? i + 1 : invalidIndex;
		std::memcpy(slot, &next, sizeof(next));
#if _DEBUG
		poisonSlot(slot);
#endif
		slot += elementSize;
	}
}

void BasePoolAllocator::debug() {
#ifndef NDEBUG
	if (backingAllocator) {
		backingAllocator->check(buffer, epoch);
	}
#endif
}

#if _DEBUG

// Fills everything after the free-list link with a recognizable pattern.
void BasePoolAllocator::poisonSlot(void* slot) const {
	std::memset(static_cast<char*>(slot) + sizeof(FreeSlot), poisonByte, elementSize - sizeof(FreeSlot));
}

bool BasePoolAllocator::isPoisoned(const void* slot) const {
	const unsigned char* bytes = static_cast<const unsigned char*>(slot);
	for (size_t i = sizeof(FreeSlot); i < elementSize; ++i) {
		if (bytes[i] != poisonByte) {
			return false;
		}
	}
	return true;
}
#endif

} // namespace Typhoon
