#include "vmeta.h"
#include <atomic>
#include <concepts>
#include <iostream>
#include <string>
#include <thread>

namespace
{
void check(bool condition, const char* expression)
{
    if (!condition)
    {
        throw std::runtime_error(expression);
    }
}
#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__)

template <typename Exception, typename Function> void throws(Function function)
{
    try
    {
        function();
    }
    catch (const Exception&)
    {
        return;
    }
    throw std::runtime_error("expected exception was not thrown");
}

struct Subject
{
    V_META(Subject, vstd::meta::empty, V_METHOD(Subject, text, const std::string&),
           V_METHOD(Subject, length, int, const std::string&), V_METHOD(Subject, bump, void, int&),
           V_METHOD(Subject, take, int, std::string&&), V_METHOD(Subject, payload, std::any),
           V_METHOD(Subject, unpack, int, std::any), V_METHOD(Subject, four, int, int, int, int, int),
           V_METHOD(Subject, seven, int, int, int, int, int, int, int, int), V_METHOD(Subject, mark),
           V_METHOD(Subject, overloaded, int, int), V_METHOD(Subject, overloaded, int, std::string),
           V_PROPERTY(Subject, int, number, getNumber, setNumber))
  public:
    std::string value = std::string(256, 'a');
    int number = 0;
    const std::string& text() const
    {
        return value;
    }
    int length(const std::string& text) const
    {
        return static_cast<int>(text.size());
    }
    void bump(int& value)
    {
        ++value;
    }
    int take(std::string&& value)
    {
        return static_cast<int>(value.size());
    }
    std::any payload()
    {
        return 42;
    }
    int unpack(std::any value)
    {
        return std::any_cast<int>(value);
    }
    int four(int a, int b, int c, int d)
    {
        return a + b + c + d;
    }
    int seven(int a, int b, int c, int d, int e, int f, int g)
    {
        return a + b + c + d + e + f + g;
    }
    void mark()
    {
        number = 9;
    }
    int overloaded(int value)
    {
        return value;
    }
    int overloaded(std::string value)
    {
        return static_cast<int>(value.size());
    }
    int getNumber() const noexcept
    {
        return number;
    }
    void setNumber(int value)
    {
        number = value;
    }
};

struct AccessorSubject
{
    V_META(AccessorSubject, vstd::meta::empty, V_PROPERTY(AccessorSubject, std::string, label, getLabel, setLabel),
           V_METHOD(AccessorSubject, qualified, int))
  public:
    std::string label;
    const std::string& getLabel() const
    {
        return label;
    }
    void setLabel(const std::string& value)
    {
        label = value;
    }
    int qualified()
    {
        return 1;
    }
    int qualified() const
    {
        return 2;
    }
};

struct Empty
{
    V_META(Empty, vstd::meta::empty)
};
struct Base
{
    V_META(Base, vstd::meta::empty, V_METHOD(Base, id, int))
  public:
    virtual ~Base() = default;
    int id()
    {
        return 1;
    }
};
struct Middle : Base
{
    V_META(Middle, Base)
};
struct Derived : Middle
{
    V_META(Derived, Middle, V_METHOD(Derived, id, int))
  public:
    int id()
    {
        return 3;
    }
};
struct InheritedMetadata : Derived
{
};
template <typename T> struct Wrapper : T
{
    V_META_NAMED(Wrapper<T>, T, "Wrapper<" + T::static_meta()->name() + ">")
};

template <typename T>
concept OwnMetadata = requires {
    typename T::meta_type;
    typename T::meta_base_type;
    requires std::same_as<T, typename T::meta_type>;
};

static_assert(OwnMetadata<Base>);
static_assert(OwnMetadata<Middle>);
static_assert(OwnMetadata<Derived>);
static_assert(OwnMetadata<Wrapper<Derived>>);
static_assert(!OwnMetadata<InheritedMetadata>);
static_assert(!OwnMetadata<vstd::meta::empty>);
static_assert(std::same_as<Base::meta_base_type, vstd::meta::empty>);
static_assert(std::same_as<Middle::meta_base_type, Base>);
static_assert(std::same_as<Derived::meta_base_type, Middle>);
static_assert(std::same_as<Wrapper<Derived>::meta_base_type, Derived>);
static_assert(std::same_as<Wrapper<Derived>::meta_base_type::meta_base_type::meta_base_type, Base>);
static_assert(std::same_as<InheritedMetadata::meta_type, Derived>);

struct Collision
{
    V_META(Collision, vstd::meta::empty, V_METHOD(Collision, f, int, int), V_METHOD(Collision, f, int, const int&))
  public:
    int f(int value)
    {
        return value;
    }
    int f(const int& value)
    {
        return value;
    }
};
namespace alpha
{
struct Entry
{
    V_META(Entry, vstd::meta::empty)
};
} // namespace alpha
namespace beta
{
struct Entry
{
    V_META(Entry, vstd::meta::empty)
};
} // namespace beta
namespace gamma
{
struct Entry
{
    V_META_NAMED(Entry, vstd::meta::empty, "gamma::Entry")
};
} // namespace gamma
struct Throwing
{
    inline static bool fail = false;
    int value = 7;
    Throwing() = default;
    Throwing(const Throwing& other) : value(other.value)
    {
        if (fail)
        {
            throw std::runtime_error("copy failed");
        }
    }
    Throwing& operator=(const Throwing&) = default;
};
struct NonDefault
{
    int value;
    explicit NonDefault(int value) : value(value) {}
};
struct CountedValue
{
    inline static int copies = 0;
    std::string text = std::string(256, 'v');
    CountedValue() = default;
    CountedValue(const CountedValue& other) : text(other.text)
    {
        ++copies;
    }
    CountedValue(CountedValue&&) noexcept = default;
    CountedValue& operator=(const CountedValue& other)
    {
        text = other.text;
        ++copies;
        return *this;
    }
    CountedValue& operator=(CountedValue&&) noexcept = default;
};
struct OwnershipSubject
{
    V_META(OwnershipSubject, vstd::meta::empty, V_PROPERTY(OwnershipSubject, CountedValue, value, getValue, setValue),
           V_METHOD(OwnershipSubject, createValue, CountedValue))
  public:
    CountedValue value;
    const CountedValue& getValue() const
    {
        return value;
    }
    void setValue(CountedValue input)
    {
        value = std::move(input);
    }
    CountedValue createValue()
    {
        return CountedValue();
    }
};
struct RegistrationArgument
{
    inline static int copies = 0;
    std::shared_ptr<vstd::property> value;
    explicit RegistrationArgument(std::shared_ptr<vstd::property> value) : value(std::move(value)) {}
    RegistrationArgument(const RegistrationArgument& other) : value(other.value)
    {
        ++copies;
    }
    RegistrationArgument(RegistrationArgument&&) noexcept = default;
    operator std::shared_ptr<vstd::property>() const&
    {
        return value;
    }
    operator std::shared_ptr<vstd::property>() &&
    {
        return std::move(value);
    }
};
struct LegacyProperty : vstd::property
{
    int value = 0;
    std::string name() const override
    {
        return "legacy";
    }
    std::any get(const std::any&) const override
    {
        return value;
    }
    void set(const std::any&, const std::any& input) override
    {
        value = std::any_cast<int>(input);
    }
    std::type_index object_type() const override
    {
        return typeid(Subject);
    }
    std::type_index value_type() const override
    {
        return typeid(int);
    }
};

struct LvalueRegistrationArgument
{
    std::shared_ptr<vstd::property> value;
    operator std::shared_ptr<vstd::property>() &
    {
        return value;
    }
};

template <typename T>
concept CanDeclareProperty = requires {
    typename vstd::detail::property_impl<Subject, T>;
    typename vstd::detail::dynamic_property_impl<Subject, T>;
};
template <typename T>
concept CanSetDynamicProperty =
    requires(vstd::meta& meta, std::shared_ptr<Subject> object, std::remove_cvref_t<T>& value) {
        meta.template set_dynamic_property<Subject, T>("value", object, value);
    };
static_assert(CanDeclareProperty<std::string>);
static_assert(!CanDeclareProperty<std::string&>);
static_assert(!CanDeclareProperty<const std::string&>);
static_assert(!CanDeclareProperty<std::string&&>);
static_assert(!CanSetDynamicProperty<std::string&>);
static_assert(!CanSetDynamicProperty<const std::string&>);
static_assert(!CanSetDynamicProperty<std::string&&>);

template <typename R>
concept CanInvokeResult =
    requires(vstd::meta& meta, std::shared_ptr<Subject> object) { meta.template invoke_method<R>("text", object); };
template <typename R>
concept CanCastTemporary = requires { vstd::any_cast<R>(std::any(1)); };
static_assert(!CanInvokeResult<const std::string&>);
static_assert(!CanCastTemporary<const int&>);
static_assert(!CanCastTemporary<int&>);
static_assert(!CanCastTemporary<int&&>);
static_assert(CanCastTemporary<CountedValue>);
static_assert(std::copy_constructible<vstd::meta>);
static_assert(std::is_copy_assignable_v<vstd::meta>);
static_assert(std::is_nothrow_move_constructible_v<vstd::meta>);
static_assert(std::is_nothrow_move_assignable_v<vstd::meta>);
static_assert(
    !vstd::detail::MetaCallable<decltype([](Subject*, std::unique_ptr<int>) {}), Subject, void, std::unique_ptr<int>>);

template <int I> struct ConcurrentRoot
{
    V_META_NAMED(ConcurrentRoot, vstd::meta::empty, "ConcurrentRoot" + std::to_string(I))
};
template <int I> struct ConcurrentChild : ConcurrentRoot<I>
{
    using Super = ConcurrentRoot<I>;
    V_META_NAMED(ConcurrentChild, Super, "ConcurrentChild" + std::to_string(I))
};

void values()
{
    auto accessors = std::make_shared<AccessorSubject>();
    accessors->meta()->set_property("label", accessors, std::string("compatible"));
    CHECK(accessors->meta()->get_property<AccessorSubject, std::string>("label", accessors) == "compatible");
    CHECK(accessors->meta()->invoke_method<std::string>("getLabel", accessors) == "compatible");
    accessors->meta()->invoke_method<void>("setLabel", accessors, std::string("updated"));
    CHECK(accessors->label == "updated");
    CHECK(accessors->meta()->invoke_method<int>("qualified", accessors) == 1);

    auto object = std::make_shared<Subject>();
    auto meta = object->meta();
    CHECK(Empty::static_meta());
    CHECK(meta->invoke_method<int>("four", object, 1, 2, 3, 4) == 10);
    CHECK(meta->invoke_method<int>("seven", object, 1, 2, 3, 4, 5, 6, 7) == 28);
    meta->invoke_method<void>("mark", object);
    CHECK(meta->get_property<Subject, int>("number", object) == 9);
    meta->set_property("number", object, 4);
    CHECK(object->number == 4);
    CHECK(meta->invoke_method<int>("overloaded", object, 5) == 5);
    CHECK(meta->invoke_method<int>("overloaded", object, std::string("abc")) == 3);
    CHECK(std::any_cast<int>(meta->invoke_method<std::any>("payload", object)) == 42);
    CHECK(meta->invoke_method<int>("unpack", object, std::any(42)) == 42);
    meta->set_dynamic_property("any", object, std::any(42));
    CHECK(std::any_cast<int>(meta->get_property<Subject, std::any>("any", object)) == 42);
    meta->set_dynamic_property("any", object, std::any(std::string("next")));
    CHECK(std::any_cast<std::string>(meta->get_property<Subject, std::any>("any", object)) == "next");
    CHECK(meta->get_property_type(object, "any") == typeid(std::any));
    meta->set_dynamic_property("nondefault", object, NonDefault(42));
    CHECK(meta->get_property<Subject, NonDefault>("nondefault", object).value == 42);
}

void references()
{
    auto object = std::make_shared<Subject>();
    auto meta = object->meta();
    auto text = meta->invoke_method<std::string>("text", object);
    object->value.clear();
    CHECK(text.size() == 256);
    vstd::register_any_type<std::string, std::string>();
    CHECK(meta->invoke_method<int>("length", object, text) == 256);
    vstd::register_any_type<std::string, const char*>();
    auto method = meta->find_method<Subject, std::string>("length", object);
    CHECK(std::any_cast<int>(method->invoke({object, "converted"})) == 9);
    int value = 5;
    meta->invoke_method<void>("bump", object, std::ref(value));
    CHECK(value == 6);
    throws<std::invalid_argument>([&] { meta->invoke_method<void>("bump", object, value); });
    CHECK(meta->invoke_method<int>("length", object, std::cref(text)) == 256);
    CHECK(meta->invoke_method<int>("take", object, std::string("move")) == 4);
    std::any owned = std::string(256, 'b');
    CHECK(&vstd::any_cast<const std::string&>(owned) == std::any_cast<std::string>(&owned));
    throws<std::bad_any_cast>([&] { vstd::any_cast<const long&>(owned); });
}

void ownership()
{
    vstd::register_any_type<CountedValue, CountedValue>();
    std::any owned = CountedValue();
    CountedValue::copies = 0;
    auto borrowed_copy = vstd::any_cast<CountedValue>(owned);
    CHECK(CountedValue::copies == 1);
    CHECK(borrowed_copy.text.size() == 256);
    CHECK(std::any_cast<const CountedValue&>(owned).text.size() == 256);
    CountedValue::copies = 0;
    auto consumed = vstd::any_cast<CountedValue>(std::move(owned));
    CHECK(CountedValue::copies == 0);
    CHECK(consumed.text.size() == 256);

    std::any erased = CountedValue();
    CountedValue::copies = 0;
    auto moved_erased = vstd::any_cast<std::any>(std::move(erased));
    CHECK(CountedValue::copies == 0);
    CHECK(moved_erased.type() == typeid(CountedValue));
    CHECK(std::any_cast<const CountedValue&>(moved_erased).text.size() == 256);
    const std::any constant = CountedValue();
    CountedValue::copies = 0;
    CHECK(vstd::any_cast<CountedValue>(std::move(constant)).text.size() == 256);
    CHECK(CountedValue::copies == 1);
    throws<std::bad_any_cast>([] { vstd::any_cast<CountedValue>(std::any()); });
    vstd::register_any_type<std::string, const char*>();
    CHECK(vstd::any_cast<std::string>(std::any("converted")) == "converted");

    auto object = std::make_shared<OwnershipSubject>();
    auto meta = object->meta();
    CountedValue::copies = 0;
    CHECK(meta->invoke_method<CountedValue>("createValue", object).text.size() == 256);
    CHECK(CountedValue::copies == 0);
    CountedValue::copies = 0;
    auto property_value = meta->get_property<OwnershipSubject, CountedValue>("value", object);
    CHECK(CountedValue::copies == 1);
    object->value.text.clear();
    CHECK(property_value.text.size() == 256);
    CountedValue::copies = 0;
    meta->set_property("value", object, CountedValue());
    CHECK(CountedValue::copies == 0);
    CHECK(object->value.text.size() == 256);
    CountedValue input;
    CountedValue::copies = 0;
    meta->set_property("value", object, input);
    CHECK(CountedValue::copies == 1);
    CHECK(input.text.size() == 256);
    const CountedValue constant_input;
    CountedValue::copies = 0;
    meta->set_property("value", object, std::move(constant_input));
    CHECK(CountedValue::copies == 1);
    std::any erased_input = CountedValue();
    CountedValue::copies = 0;
    meta->set_property("value", object, std::move(erased_input));
    CHECK(CountedValue::copies == 0);

    CountedValue::copies = 0;
    meta->set_dynamic_property("owned", object, CountedValue());
    CHECK(CountedValue::copies == 0);
    meta->set_dynamic_property("owned", object, CountedValue());
    CHECK(CountedValue::copies == 0);
    CountedValue::copies = 0;
    meta->set_dynamic_property("copied", object, input);
    CHECK(CountedValue::copies == 1);
    CountedValue::copies = 0;
    meta->set_dynamic_property("copied", object, input);
    CHECK(CountedValue::copies == 1);
    CHECK(input.text.size() == 256);
    CountedValue::copies = 0;
    meta->set_dynamic_property("constant", object, std::move(constant_input));
    CHECK(CountedValue::copies == 1);
    CountedValue::copies = 0;
    meta->set_dynamic_property("erased", object, std::any(CountedValue()));
    meta->set_dynamic_property("erased", object, std::any(CountedValue()));
    CHECK(CountedValue::copies == 0);
    CHECK(meta->get_property_type(object, "erased") == typeid(std::any));
    CHECK(meta->get_property<OwnershipSubject, std::any>("erased", object).type() == typeid(CountedValue));

    auto legacy = std::make_shared<LegacyProperty>();
    auto legacy_meta = std::make_shared<vstd::meta>("legacy", nullptr, legacy);
    legacy_meta->set_property("legacy", std::make_shared<Subject>(), 12);
    CHECK(legacy->value == 12);
}

auto integer_property(std::string name, int value)
{
    return std::make_shared<vstd::detail::property_impl<Subject, int>>(
        std::move(name), [value](Subject*) { return value; }, [](Subject*, int) {});
}

auto integer_method(std::string name, int value)
{
    return std::make_shared<vstd::detail::method_impl<Subject, int>>(
        std::move(name), [value](Subject*) { return value; }, true);
}

template <std::size_t... I> void registration(std::index_sequence<I...>)
{
    RegistrationArgument::copies = 0;
    auto metadata = std::make_shared<vstd::meta>(
        "registration", nullptr,
        RegistrationArgument(integer_property("property" + std::to_string(I), static_cast<int>(I)))...);
    CHECK(RegistrationArgument::copies == 0);
    CHECK(metadata->properties(std::make_shared<Subject>())->size() == sizeof...(I));
    auto duplicate = integer_property("duplicate", 0);
    throws<std::invalid_argument>([&] { vstd::meta("duplicate", nullptr, duplicate, duplicate); });
    throws<std::invalid_argument>([] { vstd::meta("null", nullptr, std::shared_ptr<vstd::property>()); });
    vstd::meta empty("empty", nullptr, vstd::meta::empty());
    CHECK(empty.properties(std::make_shared<Subject>())->empty());
    vstd::meta legacy("legacy_registration", nullptr, LvalueRegistrationArgument{integer_property("legacy", 1)});
    CHECK(legacy.has_property("legacy", std::make_shared<Subject>()));
}

void enumeration()
{
    auto object = std::make_shared<Subject>();
    auto base =
        std::make_shared<vstd::meta>("base", nullptr, integer_property("shared", 1), integer_property("base", 1),
                                     integer_method("shared", 1), integer_method("base", 1));
    auto metadata =
        std::make_shared<vstd::meta>("derived", base, integer_property("shared", 2), integer_property("derived", 2),
                                     integer_method("shared", 2), integer_method("derived", 2));
    CHECK(metadata->get_property<Subject, int>("shared", object) == 2);
    CHECK(metadata->invoke_method<int>("shared", object) == 2);
    CHECK(metadata->properties(object)->size() == 3);
    CHECK(metadata->methods(object)->size() == 3);
    CHECK(metadata->inherits("base"));
    CHECK(metadata->super() == base);

    auto expected_properties = metadata->properties(object);
    std::set<std::shared_ptr<vstd::property>> properties;
    metadata->for_all_properties(object,
                                 [&](auto property)
                                 {
                                     properties.insert(property);
                                     metadata->set_dynamic_property("shared", object, 3);
                                     metadata->set_dynamic_property("added", object, 4);
                                 });
    CHECK(properties == *expected_properties);
    CHECK(metadata->get_property<Subject, int>("shared", object) == 3);
    CHECK(metadata->properties(object)->size() == 4);
    properties.clear();
    metadata->for_all_properties(object, [&](auto property) { properties.insert(property); });
    CHECK(properties == *metadata->properties(object));

    metadata->set_method<Subject, int>("shared", object, [](Subject*) { return 3; });
    auto expected_methods = metadata->methods(object);
    std::set<std::shared_ptr<vstd::method>> methods;
    metadata->for_all_methods(object,
                              [&](auto method)
                              {
                                  methods.insert(method);
                                  metadata->set_method<Subject, int>("shared", object, [](Subject*) { return 4; });
                                  metadata->set_method<Subject, int>("added", object, [](Subject*) { return 5; });
                              });
    CHECK(methods == *expected_methods);
    CHECK(metadata->invoke_method<int>("shared", object) == 4);
    CHECK(metadata->methods(object)->size() == 4);
    int visited = 0;
    metadata->for_properties(object, [&](auto) { return ++visited == 1; });
    CHECK(visited == 1);
    visited = 0;
    metadata->for_methods(object, [&](auto) { return ++visited == 1; });
    CHECK(visited == 1);

    for (bool dynamic : {false, true})
    {
        auto current = std::make_shared<Subject>();
        auto owner = std::make_shared<vstd::meta>("temporary", nullptr, integer_property("first", 1),
                                                  integer_property("second", 2));
        if (dynamic)
        {
            owner->set_dynamic_property("third", current, 3);
        }
        std::weak_ptr<vstd::meta> lifetime = owner;
        visited = 0;
        owner->for_all_properties(current,
                                  [&](auto property)
                                  {
                                      owner.reset();
                                      CHECK(lifetime.expired());
                                      CHECK(!property->name().empty());
                                      ++visited;
                                  });
        CHECK(visited == (dynamic ? 3 : 2));

        owner =
            std::make_shared<vstd::meta>("temporary", nullptr, integer_method("first", 1), integer_method("second", 2));
        if (dynamic)
        {
            owner->set_method<Subject, int>("third", current, [](Subject*) { return 3; });
        }
        lifetime = owner;
        visited = 0;
        owner->for_all_methods(current,
                               [&](auto method)
                               {
                                   owner.reset();
                                   CHECK(lifetime.expired());
                                   CHECK(!method->name().empty());
                                   ++visited;
                               });
        CHECK(visited == (dynamic ? 3 : 2));
    }
}

void metadata_reassignment()
{
    auto object = std::make_shared<Subject>();
    const auto property_value = [&](const vstd::meta& metadata, const std::string& name)
    {
        int value = -1;
        metadata.for_all_properties(object,
                                    [&](auto property)
                                    {
                                        if (property->name() == name)
                                        {
                                            value = std::any_cast<int>(property->get(object));
                                        }
                                    });
        return value;
    };
    const auto method_value = [&](const vstd::meta& metadata, const std::string& name)
    {
        int value = -1;
        metadata.for_all_methods(object,
                                 [&](auto method)
                                 {
                                     if (method->name() == name)
                                     {
                                         value = std::any_cast<int>(method->invoke({object}));
                                     }
                                 });
        return value;
    };
    auto base =
        std::make_shared<vstd::meta>("base", nullptr, integer_property("value", 1), integer_property("shared", 1),
                                     integer_method("value", 1), integer_method("shared", 1));
    auto middle = std::make_shared<vstd::meta>("middle", base);
    auto derived =
        std::make_shared<vstd::meta>("derived", middle, integer_property("shared", 9), integer_method("shared", 9));
    vstd::meta copied(*derived);
    CHECK(property_value(*derived, "value") == 1);
    CHECK(method_value(copied, "value") == 1);
    *base = vstd::meta("replacement", nullptr, integer_property("value", 2), integer_method("value", 2));
    CHECK(derived->inherits("replacement"));
    CHECK(derived->get_property<Subject, int>("value", object) == 2);
    CHECK(derived->invoke_method<int>("value", object) == 2);
    CHECK(property_value(*derived, "value") == 2);
    CHECK(method_value(copied, "value") == 2);
    vstd::meta replacement("copied", nullptr, integer_property("value", 3), integer_method("value", 3));
    *base = replacement;
    CHECK(property_value(copied, "value") == 3);
    CHECK(method_value(*derived, "value") == 3);

    auto ancestor = std::make_shared<vstd::meta>("ancestor", nullptr, integer_property("ancestor", 5),
                                                 integer_property("shared", 5), integer_method("ancestor", 5),
                                                 integer_method("shared", 5));
    *base = vstd::meta("reparented", ancestor, integer_property("value", 4), integer_method("value", 4));
    CHECK(derived->inherits("ancestor"));
    CHECK(!derived->inherits("copied"));
    CHECK(property_value(*derived, "ancestor") == 5);
    CHECK(method_value(*derived, "ancestor") == 5);
    CHECK(property_value(*derived, "shared") == 9);
    CHECK(method_value(*derived, "shared") == 9);
    CHECK(property_value(copied, "value") == 4);

    *base = vstd::meta("concurrent", ancestor, integer_property("value", 6), integer_method("value", 6));
    std::atomic<int> failures = 0;
    std::vector<std::thread> readers;
    for (int i = 0; i < 8; ++i)
    {
        readers.emplace_back(
            [&]
            {
                for (int visit = 0; visit < 32; ++visit)
                {
                    if (property_value(*derived, "value") != 6 || method_value(copied, "value") != 6)
                    {
                        ++failures;
                    }
                }
            });
    }
    for (auto& reader : readers)
    {
        reader.join();
    }
    CHECK(failures == 0);

    auto expected_properties = derived->properties(object);
    std::set<std::shared_ptr<vstd::property>> properties;
    derived->for_all_properties(object,
                                [&](auto property)
                                {
                                    properties.insert(property);
                                    if (properties.size() == 1)
                                    {
                                        *base = vstd::meta("callback", ancestor, integer_property("value", 7),
                                                           integer_method("value", 7));
                                        CHECK(property_value(*derived, "value") == 7);
                                    }
                                });
    CHECK(properties == *expected_properties);
    auto expected_methods = derived->methods(object);
    std::set<std::shared_ptr<vstd::method>> methods;
    derived->for_all_methods(object,
                             [&](auto method)
                             {
                                 methods.insert(method);
                                 if (methods.size() == 1)
                                 {
                                     *base = vstd::meta("callback", ancestor, integer_property("value", 8),
                                                        integer_method("value", 8));
                                     CHECK(method_value(*derived, "value") == 8);
                                 }
                             });
    CHECK(methods == *expected_methods);

    vstd::meta moved(std::move(copied));
    CHECK(property_value(moved, "value") == 8);
    CHECK(copied.properties(object));
    CHECK(copied.methods(object));
    copied = moved;
    CHECK(method_value(copied, "value") == 8);
    replacement = std::move(copied);
    CHECK(property_value(replacement, "value") == 8);
    CHECK(copied.properties(object));
}

void dynamic_state()
{
    auto original = std::make_shared<Subject>();
    auto meta = original->meta();
    meta->set_dynamic_property("health", original, 100);
    meta->set_method<Subject, int>("counter", original, [count = 0](Subject*) mutable { return ++count; });
    CHECK(meta->invoke_method<int>("counter", original) == 1);
    auto copy = std::make_shared<Subject>(*original);
    meta->set_dynamic_property("health", copy, 25);
    CHECK(meta->get_property<Subject, int>("health", original) == 100);
    CHECK(meta->get_property<Subject, int>("health", copy) == 25);
    CHECK(meta->invoke_method<int>("counter", copy) == 2);
    CHECK(meta->invoke_method<int>("counter", original) == 2);
    *copy = *original;
    meta->set_dynamic_property("health", copy, 50);
    CHECK(meta->get_property<Subject, int>("health", original) == 100);
    meta->set_method<Subject, void>("member", original, &Subject::mark);
    meta->invoke_method<void>("member", original);
    CHECK(original->number == 9);
    auto member = meta->find_method<Subject>("member", original);
    throws<std::invalid_argument>([&] { member->invoke({}); });
    throws<std::invalid_argument>([&] { member->invoke({std::shared_ptr<Subject>()}); });
    throws<std::bad_any_cast>([&] { member->invoke({42}); });
    throws<std::invalid_argument>([&] { meta->set_dynamic_property("health", original, std::string("wrong")); });
    Throwing input;
    Throwing::fail = true;
    throws<std::runtime_error>([&] { meta->set_dynamic_property("failed", original, input); });
    throws<std::runtime_error>([&] { meta->set_dynamic_property("failed_move", original, std::move(input)); });
    Throwing::fail = false;
    CHECK(!meta->has_property("failed", original));
    CHECK(!meta->has_property("failed_move", original));
    meta->set_dynamic_property("failed", original, input);
    CHECK(meta->get_property<Subject, Throwing>("failed", original).value == 7);
}

void objects()
{
    std::shared_ptr<Base> object = std::make_shared<Derived>();
    CHECK(object->meta()->invoke_method<int>("id", object) == 3);
    CHECK(vstd::any_cast<std::shared_ptr<Derived>>(std::any(object)));
    auto derived = std::dynamic_pointer_cast<Derived>(object);
    CHECK(vstd::any_cast<std::shared_ptr<Base>>(std::any(derived)) == object);
    using DerivedSet = std::set<std::shared_ptr<Derived>>;
    using BaseSet = std::set<std::shared_ptr<Base>>;
    vstd::register_any_type<BaseSet, DerivedSet>();
    CHECK(vstd::any_cast<BaseSet>(std::any(DerivedSet{derived})) == BaseSet{object});
    std::shared_ptr<Subject> null;
    auto meta = Subject::static_meta();
    throws<std::invalid_argument>([&] { meta->invoke_method<void>("mark", null); });
    throws<std::invalid_argument>([&] { meta->has_property("number", null); });
    throws<std::invalid_argument>([&] { meta->get_property<Subject, int>("number", null); });
    throws<std::invalid_argument>([&] { meta->set_property("number", null, 1); });
    throws<std::invalid_argument>([&] { meta->set_dynamic_property("number", null, 1); });
    throws<std::invalid_argument>([&] { meta->set_method<Subject, void>("mark", null, &Subject::mark); });
    throws<std::invalid_argument>([&] { meta->methods(null); });
    throws<std::invalid_argument>([&] { meta->properties(null); });
    throws<std::invalid_argument>([] { Collision::static_meta(); });
    CHECK(alpha::Entry::static_meta());
    throws<std::invalid_argument>([] { beta::Entry::static_meta(); });
    CHECK(gamma::Entry::static_meta()->name() == "gamma::Entry");
    CHECK(vstd::meta::index()->at("Entry") == alpha::Entry::static_meta());
}

void type_hierarchy()
{
    auto wrapped = std::make_shared<Wrapper<Derived>>();
    auto metadata = wrapped->meta();
    CHECK(metadata->name() == "Wrapper<Derived>");
    CHECK(metadata->inherits("Derived"));
    CHECK(metadata->inherits("Middle"));
    CHECK(metadata->inherits("Base"));
    CHECK(Wrapper<Base>::static_meta()->name() == "Wrapper<Base>");
    CHECK(Wrapper<Base>::static_meta() != metadata);
    CHECK(vstd::any_cast<std::shared_ptr<Base>>(std::any(wrapped)) == wrapped);
    CHECK(metadata->invoke_method<int>("id", wrapped) == 3);
}

template <std::size_t... I> void concurrent(std::index_sequence<I...>)
{
    std::atomic<bool> ready = false;
    std::atomic<int> failures = 0;
    auto work = [&]<std::size_t N>()
    {
        while (!ready.load(std::memory_order_acquire))
        {
            std::this_thread::yield();
        }
        try
        {
            for (int iteration = 0; iteration < 100; ++iteration)
            {
                auto value = std::make_shared<ConcurrentChild<N>>();
                CHECK(value->meta());
                CHECK(vstd::any_cast<std::shared_ptr<ConcurrentRoot<N>>>(std::any(value)));
                vstd::register_any_type<long, int>();
                CHECK(vstd::any_cast<long>(std::any(42)) == 42);
                CHECK(!vstd::meta::index()->empty());
            }
        }
        catch (...)
        {
            ++failures;
        }
    };
    std::vector<std::thread> threads;
    (threads.emplace_back([&] { work.template operator()<I>(); }), ...);
    ready.store(true, std::memory_order_release);
    for (auto& thread : threads)
    {
        thread.join();
    }
    CHECK(failures == 0);
}
} // namespace

int main()
{
    try
    {
        concurrent(std::make_index_sequence<8>());
        values();
        references();
        ownership();
        registration(std::make_index_sequence<32>());
        enumeration();
        metadata_reassignment();
        dynamic_state();
        objects();
        type_hierarchy();
        std::cout
            << "PASS: vmeta lifetime, any, inheritance, state, constraints, names, nulls and concurrent registration\n";
    }
    catch (const std::exception& exception)
    {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
