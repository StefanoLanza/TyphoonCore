#pragma once

#include <cassert>
#include <core/uncopyable.h>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace Typhoon {

class Allocator;

class BasePoolAllocator : Unmoveable {
public:
	BasePoolAllocator(Allocator& backingAllocator, size_t maxElements, size_t elementSize, size_t alignment);
	~BasePoolAllocator();

	[[nodiscard]] void*  alloc();
	void                 free(void* ptr);
	void                 clear();
	[[nodiscard]] size_t getCapacity() const;

private:
	using FreeSlot = uint32_t;

	[[nodiscard]] void allocateBackingMemory(Allocator& backingAllocator, size_t maxElements);
	char*              slotAt(FreeSlot index) const;
	void               initFreeList();
	void               debug();
#if _DEBUG
	void poisonSlot(void* slot) const;
	bool isPoisoned(const void* slot) const;
#endif

private:
	static constexpr FreeSlot invalidIndex = std::numeric_limits<FreeSlot>::max();

	Allocator* backingAllocator;
	size_t     maxElements;
	size_t     elementSize;
	size_t     alignment;
	void*      buffer;
	FreeSlot   freeHead;
	uint32_t   epoch = 0;
};

template <class T>
class PoolAllocator final {
public:
	explicit PoolAllocator(Allocator& backingAllocator, size_t maxElements)
	    : base { backingAllocator, maxElements, sizeof(T), alignof(T) } {
	}

	template <class... ArgTypes>
	[[nodiscard]] T* create(ArgTypes&&... args) {
		void* ptr = base.alloc();
		if (! ptr) {
			return nullptr;
		}
		// Parentheses (not braces): no initializer_list preference, no narrowing errors,
		// aggregates work through C++20 parenthesized aggregate initialization.
		return new (ptr) T(std::forward<ArgTypes>(args)...);
	}
	void destroy(T* ptr) {
		assert(ptr);
		std::destroy_at(ptr);
		base.free(ptr);
	}

	void clear() requires(std::is_trivially_destructible_v<T>) {
		base.clear();
	}

	size_t getCapacity() const {
		return base.getCapacity();
	}

private:
	BasePoolAllocator base;
};

} // namespace Typhoon
