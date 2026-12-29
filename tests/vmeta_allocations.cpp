#include "vmeta.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>

static std::atomic<std::size_t> allocations = 0;
void* operator new(std::size_t size)
{
    if (void* memory = std::malloc(size ? size : 1))
    {
        ++allocations;
        return memory;
    }
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept
{
    std::free(memory);
}
void operator delete(void* memory, std::size_t) noexcept
{
    std::free(memory);
}
struct AllocationSubject
{
    V_META(AllocationSubject, vstd::meta::empty, V_METHOD(AllocationSubject, add, int, int),
           V_PROPERTY(AllocationSubject, int, value, getValue, setValue))
  public:
    int value = 0;
    int add(int value)
    {
        return value + 1;
    }
    int getValue() const
    {
        return value;
    }
    void setValue(int input)
    {
        value = input;
    }
};
struct InheritedAllocationSubject : AllocationSubject
{
    V_META(InheritedAllocationSubject, AllocationSubject)
};
struct LeafSubject : InheritedAllocationSubject
{
    V_META(LeafSubject, InheritedAllocationSubject)
};
int main()
{
    const auto construction_before = allocations.load();
    LeafSubject empty;
    const auto construction_total = allocations.load() - construction_before;
    std::cout << "static-only subject sizes: " << sizeof(AllocationSubject) << "/" << sizeof(InheritedAllocationSubject)
              << "/" << sizeof(LeafSubject) << ", construction allocations: " << construction_total << '\n';
    const bool compact = sizeof(LeafSubject) == sizeof(AllocationSubject) && construction_total == 0;
    (void)empty;
    auto object = std::make_shared<AllocationSubject>();
    auto method = object->meta()->find_method<AllocationSubject, int>("add", object);
    std::vector<std::any> arguments{object, 41};
    method->invoke(arguments);
    const auto before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        if (std::any_cast<int>(method->invoke(arguments)) != 42)
        {
            return 1;
        }
    }
    const auto total = allocations.load() - before;
    std::cout << "cached integer invocations: " << total << " allocations / 1000 calls\n";
    const auto metadata_for_calls = object->meta();
    const auto type_name = metadata_for_calls->name();
    const auto lookup_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        if (vstd::meta::find_type(type_name) != metadata_for_calls)
        {
            return 1;
        }
    }
    const auto lookup_total = allocations.load() - lookup_before;
    std::cout << "single metadata lookups: " << lookup_total << " allocations / 1000 calls\n";

    const std::string field_name = "value";
    const auto dynamic_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        if (vstd::meta::find_dynamic_property(field_name, object))
        {
            return 1;
        }
    }
    const auto dynamic_total = allocations.load() - dynamic_before;
    std::cout << "dynamic field checks on a static object: " << dynamic_total << " allocations / 1000 calls\n";

    // Account for standard libraries where std::any stores a shared_ptr on the heap.
    const std::string method_name = "add";
    const auto payload_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        const std::any receiver = object;
        if (std::any_cast<const std::shared_ptr<AllocationSubject>&>(receiver) != object)
        {
            return 1;
        }
    }
    const auto payload_total = allocations.load() - payload_before;
    metadata_for_calls->invoke_method<int>(method_name, object, 41);
    const auto named_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        if (metadata_for_calls->invoke_method<int>(method_name, object, 41) != 42)
        {
            return 1;
        }
    }
    const auto named_total = allocations.load() - named_before;
    std::cout << "named integer invocations: " << named_total
              << " allocations / 1000 calls, receiver payloads: " << payload_total << '\n';
    auto inherited = std::make_shared<InheritedAllocationSubject>();
    auto metadata = inherited->meta();
    std::size_t visited = 0;
    metadata->for_all_properties(inherited, [&](auto) { ++visited; });
    metadata->for_all_methods(inherited, [&](auto) { ++visited; });
    visited = 0;
    const auto enumeration_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        metadata->for_all_properties(inherited, [&](auto) { ++visited; });
        metadata->for_all_methods(inherited, [&](auto) { ++visited; });
    }
    const auto enumeration_total = allocations.load() - enumeration_before;
    std::cout << "inherited static metadata enumeration: " << enumeration_total << " allocations / 2000 enumerations\n";
    auto leaf = std::make_shared<LeafSubject>();
    leaf->meta();
    using Root = std::shared_ptr<AllocationSubject>;
    using Child = std::shared_ptr<InheritedAllocationSubject>;
    using Leaf = std::shared_ptr<LeafSubject>;
    const std::any root = Root(leaf);
    const std::any child = Child(leaf);
    if (vstd::any_cast<Leaf>(root) != leaf)
    {
        return 1;
    }
    const auto direct_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        if (vstd::any_cast<Child>(root) != leaf || vstd::any_cast<Leaf>(child) != leaf)
        {
            return 1;
        }
    }
    const auto direct_total = allocations.load() - direct_before;
    const auto composed_before = allocations.load();
    for (int i = 0; i < 1000; ++i)
    {
        if (vstd::any_cast<Leaf>(root) != leaf)
        {
            return 1;
        }
    }
    const auto composed_total = allocations.load() - composed_before;
    std::cout << "two direct conversions vs one cached composed conversion: " << direct_total << "/" << composed_total
              << " allocations / 1000 pairs\n";
    // Some standard libraries allocate for each shared_ptr stored in std::any.
    // Reusing a path must cost no more than transporting the same two payloads separately.
    return compact && total == 0 && lookup_total == 0 && dynamic_total == 0 && named_total <= payload_total &&
                   enumeration_total == 0 && visited == 4000 && composed_total <= direct_total
               ? 0
               : 1;
}
