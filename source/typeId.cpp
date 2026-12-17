#include <core/typeId.h>

#include <algorithm>
#include <cassert>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

namespace Typhoon {

namespace {

struct TypeNameStorage {
	char string[32];
};

std::unordered_map<const void*, TypeNameStorage> idToName;
std::vector<std::pair<TypeNameStorage, TypeId>>  nameToId;

} // namespace

TypeName typeIdToName(TypeId typeId) {
	assert(typeId != nullTypeId);
	if (auto it = idToName.find(typeId.impl); it != idToName.end()) {
		return it->second.string;
	}
	return nullptr;
}

TypeId typeNameToId(const char* typeName) {
	assert(typeName);
	auto it = std::find_if(nameToId.begin(), nameToId.end(), [typeName](auto&& pair) { return ! strcmp(pair.first.string, typeName); });
	if (it != nameToId.end()) {
		return it->second;
	}
	return nullTypeId;
}

void registerTypeName(TypeId id, const char* typeName) {
	TypeNameStorage s;
	assert(strlen(typeName) < std::size(s.string));
#if defined(_MSC_VER)
	strncpy_s(s.string, typeName, std::size(s.string));
#else
	strncpy(s.string, typeName, std::size(s.string) - 1);
	s.string[std::size(s.string) - 1] = 0; // null terminate
#endif
	[[maybe_unused]] auto r = idToName.insert({ id.impl, s });
	if (r.second) {
		nameToId.push_back({ s, id });
	}
	// else already registered
}

#if 1
constexpr auto intTypeId = typeId_v<int>;
constexpr auto floatTypeId = typeId_v<float>;
constexpr auto u64TypeId = typeId_v<unsigned __int64>;
constexpr auto size_tTypeId = typeId_v<size_t>;
static_assert(intTypeId != floatTypeId);
namespace {
struct A;
struct B;
static_assert(typeId_v<int> == typeId_v<int>);
static_assert(typeId_v<int> != typeId_v<float>);
static_assert(typeId_v<int> == typeId_v<const int>);
// static_assert(typeId_v<int>() == getTypeId<int&>());
// static_assert(typeId_v<int>() == getTypeId<const int&>());
static_assert(typeId_v<int*> != typeId_v<const int*>);
static_assert(typeId_v<A> != typeId_v<B>); // works on incomplete types
static_assert(! static_cast<bool>(nullTypeId));
static_assert(typeId_v<int> == typeId_v<int>);
#endif

} // namespace

} // namespace Typhoon
