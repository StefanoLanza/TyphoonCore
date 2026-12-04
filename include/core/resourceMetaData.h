#pragma once

#include <string_view>

namespace Typhoon {

struct ResourceMetaData {
	std::string_view name;
	std::string_view path;
};

} // namespace Typhoon
