#pragma once

#include <core/hash.h>
#include <core/id.h>
#include <cstdint>

namespace Typhoon {

struct StringTag;
using StringId = Id<StringTag, uint32_t, -1>;

struct StringRef {
	constexpr StringRef(StringId id)
	    : id { id } {
	}
	constexpr StringRef(const char* str)
	    : str { str }
	    , hash { hash32(std::string_view { str }) } {
	}

	StringId    id {};
	const char* str = nullptr;
	uint32_t    hash = 0;
};

} // namespace Typhoon
