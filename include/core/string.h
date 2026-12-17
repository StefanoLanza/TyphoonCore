#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include <core/allocator.h>

namespace Typhoon {

class String final {
public:
	String() = default;
	String(const char* str, Allocator& allocator) {
		assert(str);
		assign(str, std::strlen(str), allocator);
	}
	String(std::string_view sv, Allocator& allocator) {
		assign(sv.data(), sv.size(), allocator);
	}

#ifndef NDEBUG
	~String() {
		assert(getSize() == 0);
	}
#endif

	String(String&& rhs) noexcept {
		std::swap(storage, rhs.storage);
	}

	String(const String&) = delete;
	String& operator=(const String&) = delete;

	String& operator=(String&& rhs) noexcept {
		std::swap(storage, rhs.storage);
		return *this;
	}

	void destroy(Allocator& allocator) {
		if (isHeapAllocated()) {
			void* ptr = nullptr;
			std::memcpy(&ptr, storage, sizeof ptr);
			allocator.free(ptr, getSize());
		}
		std::memset(storage, 0, sizeof storage);
	}

	bool empty() const {
		return getSize() == 0;
	}

	std::string_view sv() const {
		return { str(), getSize() };
	}

	size_t getSize() const {
		return storage[inlineCapacity - 1];
	}

	bool operator==(const String& other) const {
		return sv() == other.sv();
	}

	bool operator==(std::string_view other) const {
		return sv() == other;
	}

private:
	const char* str() const {
		const char* ptr = nullptr;
		if (isHeapAllocated()) {
			std::memcpy(&ptr, storage, sizeof ptr);
		}
		else {
			ptr = reinterpret_cast<const char*>(storage);
		}
		return ptr; // not null terminated
	}

	void assign(const char* str, size_t len, Allocator& allocator) {
		assert(len <= maxLen); // 1 byte to store len
		if (len > maxLen) {
			len = maxLen; // or fail loudly; never let the uint8_t wrap
		}
		if (len < inlineCapacity) {
			std::memcpy(storage, str, len);
		}
		else {
			void* mem = allocator.alloc(len, 1);
			assert(mem);
			std::memcpy(mem, str, len);
			std::memcpy(storage, &mem, sizeof mem);
		}
		storage[inlineCapacity - 1] = static_cast<uint8_t>(len);
	}
	bool isHeapAllocated() const {
		return getSize() >= inlineCapacity;
	}

private:
	static constexpr size_t inlineCapacity = 16;
	static constexpr size_t maxLen = 255;
	static_assert(sizeof(void*) < inlineCapacity - 1);
	uint8_t storage[inlineCapacity] {};
};

} // namespace Typhoon
