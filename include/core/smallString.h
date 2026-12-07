#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>

namespace Typhoon {

template <size_t L>
class SmallString {
public:
	SmallString() {
		storage[0] = 0;
	}

	SmallString(const char* str);
	SmallString(std::string_view sv);

	SmallString<L>& operator=(const char* str);
	SmallString<L>& operator=(std::string_view sv);

	void clear() {
		storage[0] = 0;
	}

	bool empty() const {
		return storage[0] == 0;
	}

	const char* str() const {
		return storage;
	}
	std::string_view sv() const {
		return { storage, std::strlen(storage) };
	}

	bool operator==(const SmallString& str) const {
		return (! strcmp(storage, str.storage));
	}

	bool operator==(const char* other) const {
		return ! strcmp(storage, other);
	}

	bool operator==(std::string_view other) const {
		return other == storage;
	}

private:
	char storage[L];
};

} // namespace Typhoon

#include "smallString.inl"
