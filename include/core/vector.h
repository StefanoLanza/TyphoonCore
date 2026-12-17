#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <type_traits>
#include <version>

#include <core/allocator.h>

namespace Typhoon {

template <typename T>
#ifdef __cpp_lib_concepts
requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
#endif

class Vector {
	static_assert(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>, "Vector requires T to be move- or copy-constructible");

public:
	using value_type = T;
	using size_type = std::size_t;
	using iterator = T*;
	using const_iterator = const T*;

	explicit Vector(Allocator& allocator)
	    : _allocator { &allocator }
	    , _data(nullptr)
	    , _size(0)
	    , _cap(0) {
	}

	explicit Vector(Allocator& allocator, size_t n)
	    : _allocator { &allocator }
	    , _data(nullptr)
	    , _size(0)
	    , _cap(0) {
		resize(n);
	}

	Vector(Allocator& allocator, std::initializer_list<T> list) requires(std::is_copy_constructible_v<T>)
	    : _allocator { &allocator }
	    , _data(nullptr)
	    , _size(0)
	    , _cap(0) {
		reserve(list.size());
		std::uninitialized_copy(list.begin(), list.end(), _data);
		_size = list.size();
	}

	// Copy constructor: the new vector uses the source's allocator
	Vector(const Vector& o) requires(std::is_copy_constructible_v<T>)
	    : _allocator { o._allocator }
	    , _data(nullptr)
	    , _size(0)
	    , _cap(0) {
		reserve(o._size);
		std::uninitialized_copy(o.data(), o.data() + o._size, _data);
		_size = o._size;
	}

	// Copy assignment: elements are copied, this vector keeps its own allocator
	Vector& operator=(const Vector& o) requires(std::is_copy_constructible_v<T>) {
		if (this == &o) {
			return *this;
		}
		destroyElements();
		_size = 0;
		reserve(o._size);
		std::uninitialized_copy(o.data(), o.data() + o._size, _data);
		_size = o._size;
		return *this;
	}

	Vector(Vector&& o) noexcept
	    : _allocator { o._allocator }
	    , _data(o._data)
	    , _size(o._size)
	    , _cap(o._cap) {
		o._data = nullptr;
		o._size = 0;
		o._cap = 0;
#ifndef NDEBUG
		_epoch = o._epoch;
		o._epoch = 0;
#endif
	}

	Vector& operator=(Vector&& o) noexcept {
		if (this != &o) {
			assert(_allocator == o._allocator && "Move-assigning between vectors with different allocators");
			destroyElements();
			freeStorage();
			_data = o._data;
			_size = o._size;
			_cap = o._cap;
			o._data = nullptr;
			o._size = 0;
			o._cap = 0;
#ifndef NDEBUG
			_epoch = o._epoch;
			o._epoch = 0;
#endif
		}
		return *this;
	}

	~Vector() {
		destroyElements();
		freeStorage();
	}

	T& push_back(const T& v) {
		return emplace_back(v);
	}

	T& push_back(T&& v) {
		return emplace_back(std::move(v));
	}

	void pop_back() {
		assert(_size > 0);
		if constexpr (! std::is_trivially_destructible_v<T>) {
			std::destroy_at(_data + _size - 1);
		}
		--_size;
	}

	void pop_front() {
		erase(begin());
	}

	template <typename... Args>
	T& emplace_back(Args&&... args) {
		if (_size == _cap) {
			reallocate(grow_to(_size + 1));
		}
		debug();
		T* slot = ::new (_data + _size) T(std::forward<Args>(args)...);
		++_size;
		return *slot;
	}

	T& operator[](size_t i) {
		assert(i < _size);
		debug();
		return _data[i];
	}
	const T& operator[](size_t i) const {
		assert(i < _size);
		debug();
		return _data[i];
	}

	T& front() {
		assert(_size > 0);
		debug();
		return _data[0];
	}
	const T& front() const {
		assert(_size > 0);
		debug();
		return _data[0];
	}

	T& back() {
		assert(_size > 0);
		debug();
		return _data[_size - 1];
	}
	const T& back() const {
		assert(_size > 0);
		debug();
		return _data[_size - 1];
	}

	T* data() {
		debug();
		return _data;
	}
	const T* data() const {
		debug();
		return _data;
	}

	size_t size() const {
		return _size;
	}
	size_t capacity() const {
		return _cap;
	}
	bool empty() const {
		return _size == 0;
	}

	void reserve(size_t new_cap) {
		if (new_cap <= _cap) {
			return;
		}
		reallocate(new_cap);
	}

	void resize(size_t new_size) {
		if (new_size > _cap) {
			reserve(grow_to(new_size));
		}
		debug();
		if (new_size > _size) {
			std::uninitialized_value_construct(_data + _size, _data + new_size);
		}
		else if (new_size < _size) {
			std::destroy(_data + new_size, _data + _size);
		}
		_size = new_size;
	}

	void resize(size_t new_size, const T& value) {
		if (new_size > _cap) {
			reserve(grow_to(new_size));
		}
		debug();
		if (new_size > _size) {
			std::uninitialized_fill(_data + _size, _data + new_size, value);
		}
		else if (new_size < _size) {
			std::destroy(_data + new_size, _data + _size);
		}
		_size = new_size;
	}

	void erase(iterator it) {
		erase(it, it + 1);
	}

	// erase range [first, last)
	void erase(iterator first, iterator last) {
		assert(first <= last && first >= _data && last <= _data + _size);

		size_t count = static_cast<size_t>(last - first);
		if (count == 0) {
			return;
		}
		debug();

		iterator dst = first;
		iterator src = last;
		iterator end_it = _data + _size;

		if constexpr (std::is_trivially_copyable_v<T>) {
			std::memmove(dst, src, static_cast<size_t>(end_it - src) * sizeof(T));
		}
		else {
			for (; src != end_it; ++dst, ++src) {
				if constexpr (std::is_move_assignable_v<T>) {
					*dst = std::move(*src);
				}
				else if constexpr (std::is_copy_assignable_v<T>) {
					*dst = *src;
				}
				else {
					std::destroy_at(dst);
					::new (dst) T(std::move(*src));
				}
			}
			std::destroy(end_it - count, end_it);
		}

		_size -= count;
	}

	// Destroys the elements. Heap allocators keep their storage; arena
	// allocators can't free individually, so the block is simply forgotten.
	void clear() {
		destroyElements();
		_size = 0;
		if (_allocator->isArena()) {
			_data = nullptr;
			_cap = 0;
#ifndef NDEBUG
			_epoch = 0;
#endif
		}
	}

	template <class Iter>
	void assign(Iter first, Iter last) {
		assert(last >= first);
		destroyElements();
		_size = 0;
		size_t newSize = static_cast<size_t>(std::distance(first, last));
		if (newSize > _cap) {
			reserve(grow_to(newSize));
		}
		std::uninitialized_copy(first, last, _data);
		_size = newSize;
	}

	template <class Pred>
	size_type erase_if(Pred pred) {
		auto it = std::remove_if(begin(), end(), pred);
		auto count = static_cast<size_type>(std::distance(it, end()));
		erase(it, end());
		return count;
	}

	size_type erase(const T& value) {
		auto it = std::remove(begin(), end(), value);
		auto removed = static_cast<size_type>(std::distance(it, end()));
		erase(it, end());
		return removed;
	}

	template <typename... Args>
	iterator emplace(const_iterator pos, Args&&... args) {
		assert(pos >= _data && pos <= _data + _size);
		size_t index = static_cast<size_t>(pos - _data);
		return emplace_at(index, std::forward<Args>(args)...);
	}

	template <typename... Args>
	iterator emplace_at(size_t index, Args&&... args) {
		assert(index <= _size);
		if (_size == _cap) {
			reallocate(grow_to(_size + 1));
		}
		debug();

		iterator insert_pos = _data + index;
		iterator end_it = _data + _size;

		if (insert_pos == end_it) {
			::new (insert_pos) T(std::forward<Args>(args)...);
		}
		else if constexpr (std::is_trivially_copyable_v<T>) {
			std::memmove(insert_pos + 1, insert_pos, static_cast<size_t>(end_it - insert_pos) * sizeof(T));
			::new (insert_pos) T(std::forward<Args>(args)...);
		}
		else {
			// Construct the new tail slot from the current last element (uninitialized -> move-construct).
			::new (end_it) T(std::move(*(end_it - 1)));

			// Shift everything else right by one via move-assignment (already-constructed slots).
			for (iterator it = end_it - 1; it != insert_pos; --it) {
				*it = std::move(*(it - 1));
			}

			// insert_pos now holds a moved-from value; overwrite it with the new element.
			*insert_pos = T(std::forward<Args>(args)...);
		}

		++_size;
		return insert_pos;
	}

	iterator insert(const_iterator pos, const T& value) requires(std::is_copy_constructible_v<T>) {
		return emplace(pos, value);
	}

	iterator insert(const_iterator pos, T&& value) {
		return emplace(pos, std::move(value));
	}

	// ---- iterators ----
	iterator begin() {
		return _data;
	}
	iterator end() {
		return _data + _size;
	}
	const_iterator begin() const {
		return _data;
	}
	const_iterator end() const {
		return _data + _size;
	}
	const_iterator cbegin() const {
		return _data;
	}
	const_iterator cend() const {
		return _data + _size;
	}

private:
	size_t grow_to(size_t min_needed) const {
		size_t n = (_cap ? _cap * 2 : 1);
		while (n < min_needed) {
			n *= 2;
		}
		return n;
	}

	// Releases the block (heap only) and forgets it. Arena blocks return to
	// the arena on reset.
	void freeStorage() {
		if (_data && ! _allocator->isArena()) {
			_allocator->free(_data, _cap * sizeof(T));
		}
		_data = nullptr;
		_cap = 0;
	}

	void destroyElements() {
		debug();
		std::destroy(_data, _data + _size);
	}

	void reallocate(size_t new_cap) {
		if constexpr (std::is_trivially_copyable_v<T>) {
			void* p = _allocator->realloc(_data, _cap * sizeof(T), new_cap * sizeof(T), alignof(T));
			assert(p);
			_data = static_cast<T*>(p);
		}
		else {
			// Non-trivial: must allocate fresh and move. realloc is unsafe
			// since it may memcpy objects that own resources
			void* raw = _allocator->alloc(new_cap * sizeof(T), alignof(T));
			assert(raw);
			T* new_data = static_cast<T*>(raw);
			std::uninitialized_move_n(_data, _size, new_data);
			destroyElements();
			freeStorage(); // heap: frees the old block; arena: block returns on reset
			_data = new_data;
		}

		_cap = new_cap;
#ifndef NDEBUG
		_epoch = _allocator->isArena() ? _allocator->getEpoch() : 0;
#endif
	}

	void debug() const {
#ifndef NDEBUG
		if (_data && _allocator->isArena()) {
			_allocator->check(_data, _epoch);
		}
#endif
	}

private:
	Allocator* _allocator;
	T*         _data;
	size_t     _size;
	size_t     _cap;
#ifndef NDEBUG
	uint32_t _epoch = 0;
#endif
};

} // namespace Typhoon