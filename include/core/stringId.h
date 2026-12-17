#pragma once

#include <core/hash.h>
#include <core/id.h>
#include <cstdint>

namespace Typhoon {

struct StringTag;
using StringId = Id<StringTag, uint32_t, -1>;

struct StringRef {
	constexpr StringRef() = default;

	StringRef(StringId id)
	    : id { id } {
	}

	/* template <class T>
	    requires(! std::is_array_v<std::remove_reference_t<T>>) && std::is_convertible_v<T, const char*> //
	StringRef(T&& s)
	    : str { s }
	    , hash { fnv1a32(s, std::strlen(s)) } {
	}*/

	template <size_t N>
	constexpr StringRef(const char (&s)[N])
	    : str { s }
	    , hash { fnv1a32(s, N - 1) } {
	}

	operator bool() const {
		return id || (str != nullptr);
	}

	StringId    id {};
	const char* str = nullptr;
	uint32_t    hash = 0;
};

} // namespace Typhoon
