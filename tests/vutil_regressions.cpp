// Copyright (c) 2026 Andrzej Lis. MIT License.
#include "vhex.h"
#include "vutil.h"

#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

struct Value
{
    static inline std::set<const Value*> live;
    static inline int copies_remaining = -1;
    int value;

    explicit Value(int initial) : value(initial)
    {
        live.insert(this);
    }
    Value(const Value& other) : value(other.value)
    {
        if (copies_remaining == 0)
        {
            throw std::runtime_error("copy failed");
        }
        if (copies_remaining > 0)
        {
            --copies_remaining;
        }
        live.insert(this);
    }
    Value& operator=(const Value& other)
    {
        require(live.contains(this), "array assignment requires a constructed element");
        value = other.value;
        return *this;
    }
    ~Value()
    {
        live.erase(this);
    }
};

void checkArrayLifetime()
{
    std::vector<Value> source;
    source.reserve(3);
    source.emplace_back(11);
    source.emplace_back(22);
    source.emplace_back(33);
    auto* array = vstd::as_array(source);
    require(Value::live.size() == 6, "array elements must be copy constructed");
    require(array[0].value == 11 && array[2].value == 33, "array retains values");
    std::destroy_n(array, source.size());
    vstd::deallocate(array, source.size());
    require(Value::live.size() == 3, "array elements can be destroyed before releasing storage");

    Value::copies_remaining = 1;
    bool threw = false;
    try
    {
        auto* unexpected = vstd::as_array(source);
        std::destroy_n(unexpected, source.size());
        vstd::deallocate(unexpected, source.size());
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }
    Value::copies_remaining = -1;
    require(threw && Value::live.size() == 3, "failed copying destroys partially constructed elements");
    require(vstd::as_array(std::vector<Value>{}) == nullptr, "empty arrays do not allocate storage");

    std::vector<std::string> strings{std::string(256, 'a'), std::string(256, 'b')};
    auto* copied_strings = vstd::as_array(strings);
    require(copied_strings[0] == strings[0] && copied_strings[1] == strings[1], "nontrivial string array");
    std::destroy_n(copied_strings, strings.size());
    vstd::deallocate(copied_strings, strings.size());

    std::initializer_list<int> initializer_values{4, 8, 12};
    auto* copied_values = vstd::as_array(initializer_values);
    require(copied_values[0] == 4 && copied_values[2] == 12, "initializer lists retain array support");
    vstd::deallocate(copied_values, initializer_values.size());
    require(vstd::as_array(std::initializer_list<int>{}) == nullptr, "empty initializer list does not allocate");
}

void checkBuilders()
{
    require(vstd::set(1, 2, 1, 3) == std::set<int>({1, 2, 3}), "variadic set deduplicates values");
    require(vstd::as_list(1, 2, 3) == std::list<int>({1, 2, 3}), "variadic list retains argument order");
    require(vstd::set(7) == std::set<int>({7}) && vstd::as_list(7).front() == 7,
            "single-argument builders remain supported");
}

void checkLookupAndErasure()
{
    std::list<int> values{1, 2, 2, 3};
    const auto& fixed = values;
    static_assert(std::is_same_v<decltype(vstd::get(fixed, 0)), const int*>);
    require(vstd::get(values, -1) == nullptr && vstd::get(fixed, 4) == nullptr && vstd::get(fixed, 99) == nullptr,
            "out-of-range lookup");
    require(vstd::get(values, 0) == &values.front() && vstd::get(fixed, 3) == &values.back(), "borrowed elements");
    vstd::erase_if(values, [](int x) { return x == 2; });
    vstd::erase(values, 1, [](int n, int x) { return x >= n; });
    require(values == std::list{2, 3}, "both erasure helpers stop after one match");
    require(vstd::ctn(values, 2, [](int a, int b) { return a == b; }), "custom membership predicate");

    int number = 4;
    vstd::with<void>(&number, [](int* value) { return ++*value; });
    require(number == 5 && vstd::with<int>(static_cast<int*>(nullptr), [](int* p) { return *p; }) == 0,
            "with discards results for void and defaults absent values");
    std::stop_source stop;
    stop.request_stop();
    vstd::blocking_queue<int> queue;
    queue.push(11);
    require(queue.pop(number, stop.get_token()) && number == 11 && !queue.pop(number, stop.get_token()),
            "a stopped queue still delivers an available element");
}

struct CopyProbe
{
    static inline std::size_t copies = 0;
    int value;

    explicit CopyProbe(int value) : value(value) {}
    CopyProbe(const CopyProbe& other) : value(other.value)
    {
        ++copies;
    }
    CopyProbe(CopyProbe&& other) noexcept : value(other.value) {}
    bool operator<(const CopyProbe& other) const
    {
        return value < other.value;
    }
};

struct CopyRange
{
    using value_type = CopyProbe;
    static inline std::size_t copies = 0;
    std::vector<CopyProbe> values;

    CopyRange() = default;
    CopyRange(const CopyRange& other) : values(other.values)
    {
        ++copies;
    }
    CopyRange(CopyRange&&) = default;
    auto begin()
    {
        return values.begin();
    }
    auto end()
    {
        return values.end();
    }
    auto begin() const
    {
        return values.begin();
    }
    auto end() const
    {
        return values.end();
    }
};

void checkContainerCastCopies()
{
    CopyRange source;
    for (int value = 0; value < 32; ++value)
        source.values.emplace_back(value);
    CopyProbe::copies = 0;
    CopyRange::copies = 0;
    auto result = vstd::cast<vstd::list<CopyProbe>, CopyRange>(source);
    const auto elementCopies = CopyProbe::copies;
    require(CopyRange::copies == 0, "container conversion must borrow its source range");
    require(elementCopies == source.values.size(), "container conversion copies each value into its result once");
    require(result.size() == source.values.size() && result.front().value == 0 && result.back().value == 31,
            "container conversion retains every value and its order");
    result.front().value = 100;
    require(source.values.front().value == 0, "converted values are owned independently of their source");
    const auto& constSource = source;
    CopyProbe::copies = 0;
    auto constResult = vstd::cast<vstd::list<CopyProbe>, CopyRange>(constSource);
    require(CopyRange::copies == 0 && CopyProbe::copies == source.values.size() && constResult.size() == 32,
            "const source containers retain the same bounded conversion work");
    std::cout << "container conversion: sourceCopies=" << CopyRange::copies << " elementCopies=" << elementCopies
              << " budget=" << source.values.size() << '\n';
}

void checkRangeViewCasts()
{
    std::vector<int> values{1, 2, 3, 4};
    auto selected = values | std::views::filter([](int value) { return value % 2 == 0; });
    static_assert(!std::ranges::range<const decltype(selected)>);
    require(vstd::cast<std::set<int>>(selected) == std::set<int>({2, 4}),
            "non-const-iterable views remain usable conversion sources");
    const auto constSelected = selected;
    require(vstd::cast<std::set<int>, decltype(selected)>(constSelected) == std::set<int>({2, 4}),
            "const views may be copied when their iteration requires a mutable view");
    require(vstd::cast<std::set<int>>(values | std::views::filter([](int value) { return value > 2; })) ==
                std::set<int>({3, 4}),
            "temporary views remain alive throughout conversion");
    require(vstd::cast<std::set<int>>(std::vector<int>{3, 1, 3}) == std::set<int>({1, 3}),
            "temporary containers retain destination deduplication semantics");
    struct CopyOnlyRange
    {
        using value_type = int;
        int values[3]{3, 1, 3};
        CopyOnlyRange() = default;
        CopyOnlyRange(const CopyOnlyRange&) = default;
        CopyOnlyRange(CopyOnlyRange&&) = delete;
        int* begin()
        {
            return values;
        }
        int* end()
        {
            return values + 3;
        }
    };
    require(vstd::cast<std::set<int>>(CopyOnlyRange{}) == std::set<int>({1, 3}),
            "copy-only temporary ranges retain conversion support");
    struct MovingRange
    {
        using value_type = std::shared_ptr<std::string>;
        std::vector<value_type>& values;
        auto begin() const
        {
            return std::make_move_iterator(values.begin());
        }
        auto end() const
        {
            return std::make_move_iterator(values.end());
        }
    };
    auto value = std::make_shared<std::string>("moved");
    std::vector<std::shared_ptr<std::string>> movedValues{value};
    auto moved = vstd::cast<std::set<std::shared_ptr<std::string>>>(MovingRange{movedValues});
    require(!movedValues.front() && *moved.begin() == value,
            "ranges exposing rvalue elements retain their ownership transfer semantics");
}

struct CastBase
{
    virtual ~CastBase() = default;
};

struct CastDerived : CastBase
{
};

struct OtherDerived : CastBase
{
};

void checkPointerAndPairCasts()
{
    auto derived = std::make_shared<CastDerived>();
    std::shared_ptr<CastBase> base = derived;
    require(vstd::cast<CastDerived>(base) == derived && vstd::cast<std::shared_ptr<CastDerived>>(base) == derived,
            "both shared pointer target forms retain downcast identity");
    require(vstd::cast<CastBase>(derived) == base && !vstd::cast<OtherDerived>(base),
            "upcasts and failed downcasts retain their existing results");
    require(!vstd::cast<CastDerived>(std::shared_ptr<CastBase>{}), "null pointer casts remain null");
    auto borrowed = vstd::cast<CastDerived, std::shared_ptr<CastBase>&>(base);
    require(base == derived && borrowed == derived, "explicitly borrowed pointer casts do not consume their source");
    auto moved = vstd::cast<std::shared_ptr<CastDerived>>(std::move(base));
    require(!base && moved == derived, "owning pointer casts consume rvalue sources");
    std::shared_ptr<CastBase> rejected = std::make_shared<OtherDerived>();
    std::weak_ptr<CastBase> rejectedLifetime = rejected;
    auto failed = vstd::cast<CastDerived>(std::move(rejected));
    require(!failed && !rejected && rejectedLifetime.expired(), "failed owning casts release the consumed source");

    std::pair<std::string, std::shared_ptr<CastBase>> source{std::string(256, 'k'), derived};
    auto pair = vstd::cast<std::pair<std::string, std::shared_ptr<CastDerived>>>(source);
    require(pair.first == source.first && pair.second == derived && source.second == derived,
            "pair conversion retains lvalue source ownership");
    auto movedPair = vstd::cast<std::pair<std::string, std::shared_ptr<CastDerived>>>(std::move(source));
    require(!source.second && movedPair.second == derived, "pair conversion transfers owned pointer members");
    std::string borrowedKey(256, 'b');
    std::pair<std::string&, std::shared_ptr<CastDerived>&> borrowedPair{borrowedKey, moved};
    auto copiedPair = vstd::cast<std::pair<std::string, std::shared_ptr<CastDerived>>>(borrowedPair);
    require(copiedPair.first == borrowedKey && copiedPair.second == moved && moved == derived,
            "pair conversions do not consume referenced members");

    std::map<std::string, std::shared_ptr<CastBase>> sourceMap{
        {"derived", derived}, {"other", std::make_shared<OtherDerived>()}, {"null", nullptr}};
    auto convertedMap = vstd::cast<std::map<std::string, std::shared_ptr<CastDerived>>>(sourceMap);
    require(convertedMap.size() == 3 && convertedMap.at("derived") == derived && !convertedMap.at("other") &&
                !convertedMap.at("null") && sourceMap.at("other"),
            "map conversions preserve keys, failed casts, null values and source ownership");
}

struct DescendingProbe
{
    bool operator()(const CopyProbe& left, const CopyProbe& right) const
    {
        return left.value > right.value;
    }
};

void checkDifferenceCopiesAndOrdering()
{
    std::set<CopyProbe> first;
    std::set<CopyProbe, DescendingProbe> second;
    for (int value = 0; value < 128; ++value)
    {
        first.emplace(value);
        second.emplace(value + 128);
    }
    CopyProbe key(16);
    CopyProbe::copies = 0;
    require(vstd::ctn(first, key) && CopyProbe::copies == 0, "membership lookup must borrow its key");
    auto [added, removed] = vstd::set_difference(first, second);
    require(added.size() == 128 && removed.size() == 128 && CopyProbe::copies == 256,
            "set differences copy only their returned elements despite differing input orders");
    require(added.begin()->value == 128 && removed.begin()->value == 0,
            "set difference outputs preserve their default ordering");
    std::cout << "set difference: copies=" << CopyProbe::copies << " resultEntries=" << added.size() + removed.size()
              << " budget=256\n";
    std::set<int> ascending{1, 2, 4};
    std::set<int, std::greater<int>> descending{4, 3, 2};
    auto overlap = vstd::set_difference(ascending, descending);
    require(overlap.first == std::set<int>{3} && overlap.second == std::set<int>{1},
            "overlapping inputs use their own comparators for membership");
    require(vstd::set_difference(ascending, ascending) == std::make_pair(std::set<int>{}, std::set<int>{}),
            "identical inputs have no added or removed entries");
}

struct CopyOnlyListValue
{
    int value = 7;
    CopyOnlyListValue() = default;
    CopyOnlyListValue(const CopyOnlyListValue&) = default;
    CopyOnlyListValue(CopyOnlyListValue&&) = delete;
};

struct LvalueListValue
{
    operator int() &
    {
        return 11;
    }
    explicit operator int() &&
    {
        return 12;
    }
};

void checkListOwnership()
{
    vstd::list<std::unique_ptr<int>> owned;
    owned.insert(std::make_unique<int>(9));
    require(owned.size() == 1 && *owned.front() == 9, "list insertion transfers owned move-only values");
    vstd::list<CopyOnlyListValue> copied;
    CopyOnlyListValue value;
    copied.insert(value);
    copied.insert(CopyOnlyListValue{});
    require(copied.size() == 2 && copied.front().value == 7, "list insertion retains copy-only value support");
    vstd::list<int> converted;
    converted.insert(LvalueListValue{});
    require(converted.front() == 11, "list insertion retains conversions requiring an lvalue source");
}

std::string pointerStream(const void* pointer)
{
    std::ostringstream stream;
    stream << std::hex << pointer;
    return boost::to_upper_copy(stream.str());
}

void pointerTarget() {}

std::string functionPointerStream(void (*pointer)())
{
    std::ostringstream stream;
    stream << std::hex << pointer;
    return boost::to_upper_copy(stream.str());
}

void checkPointerHex()
{
    int value = 42;
    require(vstd::to_hex(&value) == vstd::to_hex(reinterpret_cast<std::uintptr_t>(&value)),
            "raw pointer uses its integer representation");
    require(vstd::to_hex(static_cast<int*>(nullptr)) == "0", "null raw pointer");
    auto shared = std::make_shared<int>(42);
    require(vstd::to_hex(shared) == vstd::to_hex<int*>(shared.get()),
            "shared pointer retains legacy stream formatting");
    require(vstd::to_hex(shared) == pointerStream(shared.get()), "shared pointer uses native address formatting");
    auto character = std::make_shared<char>('a');
    require(vstd::to_hex(character) == pointerStream(character.get()),
            "shared character pointers format an address rather than read a C string");
    auto characters = std::make_shared<char[]>(2);
    characters[0] = 'a';
    characters[1] = '\0';
    require(vstd::to_hex(characters) == pointerStream(characters.get()), "shared character array formats an address");
    auto volatile_character = std::make_shared<volatile char>('v');
    require(vstd::to_hex(volatile_character) == pointerStream(const_cast<const char*>(volatile_character.get())),
            "shared volatile character formats an address");
    require(vstd::to_hex(std::shared_ptr<char>{}) == pointerStream(nullptr), "empty shared character pointer");
    require(vstd::to_hex(std::shared_ptr<int>{}) == pointerStream(nullptr), "empty shared object pointer");
    require(vstd::to_hex(std::shared_ptr<void>{}) == pointerStream(nullptr), "empty shared void pointer");
    std::shared_ptr<const void> erased = shared;
    require(vstd::to_hex(erased) == pointerStream(erased.get()), "shared void pointer formats an address");
    using Function = void();
    std::shared_ptr<Function> function(&pointerTarget, [](Function*) {});
    require(vstd::to_hex(function) == functionPointerStream(function.get()),
            "shared function pointer retains legacy stream formatting");
    require(vstd::to_hex(std::shared_ptr<Function>{}) == functionPointerStream(nullptr),
            "empty shared function pointer retains legacy stream formatting");
}

void checkWideHash()
{
    std::size_t expected = 0;
    for (int value = 1; value <= 12; ++value)
    {
        expected = expected * 31 + std::hash<int>{}(value);
    }
    require(vstd::hash_combine(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12) == expected,
            "wide hashes use size_t arithmetic without signed constant overflow");
    require(vstd::hash_combine(1, 2, 3) ==
                31 * 31 * std::hash<int>{}(1) + 31 * std::hash<int>{}(2) + std::hash<int>{}(3),
            "existing narrow hash values are preserved");
}

static_assert(vstd::is_set<std::set<int>>::value && !vstd::is_map<std::set<int>>::value);
static_assert(vstd::is_map<std::map<int, int>>::value && !vstd::is_set<std::map<int, int>>::value);
static_assert(!vstd::is_range<std::string>::value && !vstd::is_range<int>::value);
static_assert(vstd::is_pure_range<std::vector<int>>::value && vstd::is_container<std::set<int>>::value);
static_assert(!vstd::is_container<const std::set<int>>::value && !vstd::is_set<std::set<int>, int>::value);
static_assert(vstd::is_shared_ptr<std::shared_ptr<int>>::value);
static_assert(vstd::is_shared_ptr<const std::shared_ptr<int>&>::value);
static_assert(!vstd::is_shared_ptr<std::unique_ptr<int>>::value);
static_assert(!vstd::is_shared_ptr<std::weak_ptr<int>>::value);
static_assert(std::is_same_v<vstd::clear_type<const int&>::type, int>);
static_assert(vstd::is_same_clear<const std::string&, std::string>::value);
} // namespace

int main()
{
    try
    {
        checkArrayLifetime();
        require(Value::live.empty(), "all array test elements are destroyed");
        checkBuilders();
        checkLookupAndErasure();
        checkContainerCastCopies();
        checkRangeViewCasts();
        checkPointerAndPairCasts();
        checkDifferenceCopiesAndOrdering();
        checkListOwnership();
        checkPointerHex();
        checkWideHash();
        std::cout << "Array lifetime, builders, pointer hex, hash and type regressions passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
