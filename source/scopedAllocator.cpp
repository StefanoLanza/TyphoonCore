#include <core/scopedAllocator.h>
#include <cassert>

namespace Typhoon {

struct ScopedAllocator::Finalizer {
	void (*destructor)(void* ptr);
	void*      obj;
	Finalizer* next;
#ifndef NDEBUG
	uint32_t backingEpoch;
#endif
};

ScopedAllocator::ScopedAllocator(ArenaAllocator& backingAllocator)
    : backingAllocator { backingAllocator }
    , finalizerHead { nullptr } {
}

ScopedAllocator::~ScopedAllocator() {
	destroyAll();
}

void ScopedAllocator::registerObject(void* obj, Destructor destructor) {
	auto f = backingAllocator.alloc<Finalizer>();
	assert(f);
	f->destructor = destructor;
	f->obj = obj;
	f->next = finalizerHead;
#ifndef NDEBUG
	f->backingEpoch = backingAllocator.getEpoch();
#endif
	finalizerHead = f;
}

void ScopedAllocator::destroyAll() {
	void* last = nullptr;
	for (Finalizer *f = finalizerHead, *next = nullptr; f; f = next) {
		if (f->destructor) {
			f->destructor(f->obj);
		}
		next = f->next;
		last = f->obj;
#ifndef NDEBUG
		assert(backingAllocator.getEpoch() == f->backingEpoch);
#endif
	}
	if (last) {
		backingAllocator.reset(last);
	}
	finalizerHead = nullptr;
}

#ifndef NDEBUG
uint32_t ScopedAllocator::getEpoch() const {
	return backingAllocator.getEpoch();
}

void ScopedAllocator::debug() const {
	for (const Finalizer *f = finalizerHead, *next = nullptr; f; f = next) {
		backingAllocator.check(f, f->backingEpoch);
		backingAllocator.check(f->obj, f->backingEpoch);
	}
}
#endif

} // namespace Typhoon
