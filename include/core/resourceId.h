#pragma once

#include <cassert>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace Typhoon {

template <typename Tag, typename Raw = uint32_t, uint32_t IndexBits = std::numeric_limits<Raw>::digits / 2>
class ResourceId {
	static_assert(std::is_unsigned_v<Raw>, "Raw must be an unsigned integer type");
	static_assert(IndexBits < std::numeric_limits<Raw>::digits, "IndexBits must be less than the bits of Raw");

public:
	ResourceId() = default;

	[[nodiscard]] static ResourceId make(uint32_t index, uint32_t generation) {
		assert(index <= indexMask && generation <= genMask);
		return ResourceId { static_cast<Raw>((generation << IndexBits) | index) };
	}

	[[nodiscard]] static uint32_t nextGeneration(uint32_t generation) {
		return (generation + 1) & genMask;
	}

	[[nodiscard]] uint32_t index() const {
		return static_cast<uint32_t>(value & indexMask);
	}
	[[nodiscard]] uint32_t generation() const {
		return static_cast<uint32_t>(value >> IndexBits);
	}
	[[nodiscard]] Raw getValue() const {
		return value;
	}
	[[nodiscard]] bool isValid() const {
		return value != invalidValue;
	}
	[[nodiscard]] bool isNull() const {
		return value == invalidValue;
	}
	void reset() {
		value = invalidValue;
	}

	[[nodiscard]] explicit operator bool() const {
		return isValid();
	}

	// clang-format off
	[[nodiscard]] auto operator <=> (const ResourceId&) const = default;
	// clang-format on

private:
	static constexpr Raw invalidValue = std::numeric_limits<Raw>::max();
	static constexpr Raw indexMask = static_cast<Raw>((Raw { 1 } << IndexBits) - 1);
	static constexpr Raw genMask = static_cast<Raw>(invalidValue >> IndexBits);

	explicit ResourceId(Raw value)
	    : value { value } {
	}

	Raw value = invalidValue;
};

} // namespace Typhoon
