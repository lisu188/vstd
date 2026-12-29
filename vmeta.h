/*
 * MIT License
 * Copyright (c) 2021-2026 Andrzej Lis
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 * documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
 * WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 * OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
#pragma once
#include "vany.h"
#include <algorithm>
#include <any>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>
#define V_VOID std::type_index(typeid(void))
#define V_STRING(X) #X
namespace vstd
{
inline constexpr int meta_api_version = 3;
namespace detail
{
template <typename T> using meta_value_t = std::remove_cvref_t<std::unwrap_reference_t<std::remove_cvref_t<T>>>;
} // namespace detail
struct method_signature
{
    std::string name;
    std::vector<std::type_index> argument_types;
    method_signature() = default;
    method_signature(std::string method_name, std::vector<std::type_index> method_argument_types)
        : name(std::move(method_name)), argument_types(std::move(method_argument_types))
    {
    }
    template <typename... ArgumentTypes> static method_signature from(const std::string& method_name)
    {
        return method_signature(method_name, {std::type_index(typeid(detail::meta_value_t<ArgumentTypes>))...});
    }
    bool operator==(const method_signature&) const = default;
};
namespace detail
{
// Borrow the lookup key only for the duration of a find. Registered signatures own their storage.
struct method_key
{
    std::string_view name;
    std::span<const std::type_index> argument_types;

    method_key(const method_signature& signature) : name(signature.name), argument_types(signature.argument_types) {}
    method_key(std::string_view name, std::span<const std::type_index> types) : name(name), argument_types(types) {}
};

struct method_key_equal
{
    using is_transparent = void;
    bool operator()(method_key left, method_key right) const
    {
        return left.name == right.name && std::ranges::equal(left.argument_types, right.argument_types);
    }
};
} // namespace detail
struct method_signature_hash
{
    using is_transparent = void;
    std::size_t operator()(detail::method_key signature) const
    {
        std::size_t seed = std::hash<std::string_view>()(signature.name);
        for (const auto& type : signature.argument_types)
        {
            seed ^= type.hash_code() + 0x9e3779b9 + (seed << 6) + (seed >> 2);
        }
        return seed;
    }
};
class method
{
  public:
    virtual ~method() = default;
    virtual std::shared_ptr<method> clone() const
    {
        throw std::logic_error("vstd::meta: this method does not support cloning");
    }
    virtual std::string name() const = 0;
    virtual method_signature signature() const = 0;
    virtual std::any invoke(const std::vector<std::any>& args) const = 0;
    virtual std::any invoke_span(std::span<const std::any> args) const
    {
        return invoke(std::vector<std::any>(args.begin(), args.end()));
    }
    virtual std::type_index object_type() const = 0;
    virtual std::type_index return_type() const = 0;
    virtual std::vector<std::type_index> argument_types() const = 0;
};
class property
{
  public:
    virtual ~property() = default;
    virtual std::shared_ptr<property> clone() const
    {
        throw std::logic_error("vstd::meta: this property does not support cloning");
    }
    virtual std::string name() const = 0;
    virtual std::any get(const std::any& object) const = 0;
    virtual void set(const std::any& object, const std::any& value) = 0;
    virtual void set(const std::any& object, std::any&& value)
    {
        set(object, static_cast<const std::any&>(value));
    }
    virtual std::type_index object_type() const = 0;
    virtual std::type_index value_type() const = 0;
};
using property_map = std::unordered_map<std::string, std::shared_ptr<property>>;
using method_map =
    std::unordered_map<method_signature, std::shared_ptr<method>, method_signature_hash, detail::method_key_equal>;
namespace detail
{
struct dynamic_value
{
    std::shared_ptr<property> descriptor;
    std::any value;
};

struct dynamic_data
{
    std::unordered_map<std::string, dynamic_value> properties;
    method_map methods;

    dynamic_data() = default;
    dynamic_data(const dynamic_data& other) : properties(other.properties)
    {
        for (const auto& [key, function] : other.methods)
        {
            methods.emplace(key, function->clone());
        }
    }
};

class dynamic_owner
{
    std::unique_ptr<dynamic_data> _data;

  public:
    dynamic_owner() = default;
    dynamic_owner(const dynamic_owner& other)
        : _data(other._data ? std::make_unique<dynamic_data>(*other._data) : nullptr)
    {
    }
    dynamic_owner(dynamic_owner&&) noexcept = default;
    dynamic_owner& operator=(dynamic_owner&&) noexcept = default;
    dynamic_owner& operator=(const dynamic_owner& other)
    {
        if (this != &other)
        {
            *this = dynamic_owner(other);
        }
        return *this;
    }
    const dynamic_data* get() const noexcept
    {
        return _data.get();
    }
    dynamic_data* get() noexcept
    {
        return _data.get();
    }
    dynamic_data& ensure()
    {
        if (!_data)
        {
            _data = std::make_unique<dynamic_data>();
        }
        return *_data;
    }
};

template <typename Class> struct inherited_storage
{
};

template <typename Map> class meta_snapshot
{
    std::shared_ptr<const Map> _cached;
    std::optional<Map> _owned;

  public:
    explicit meta_snapshot(std::shared_ptr<const Map> cached) : _cached(std::move(cached)) {}
    template <typename DynamicMap> meta_snapshot(const DynamicMap& dynamic, const Map& cached) : _owned(std::in_place)
    {
        for (const auto& [key, entry] : dynamic)
        {
            if constexpr (std::same_as<typename DynamicMap::mapped_type, dynamic_value>)
            {
                _owned->emplace(key, entry.descriptor);
            }
            else
            {
                _owned->emplace(key, entry);
            }
        }
        _owned->insert(cached.begin(), cached.end());
    }
    const Map& values() const
    {
        return _cached ? *_cached : *_owned;
    }
};

template <typename T> class meta_argument
{
    using value_type = std::remove_cvref_t<T>;
    std::optional<value_type> _owned;
    const value_type* _value = nullptr;
    value_type* _mutable = nullptr;

  public:
    explicit meta_argument(const std::any& value)
    {
        if constexpr (std::is_lvalue_reference_v<T> && !std::is_const_v<std::remove_reference_t<T>>)
        {
            auto reference = std::any_cast<std::reference_wrapper<value_type>>(&value);
            if (!reference)
            {
                throw std::invalid_argument("vstd::meta: mutable reference arguments require std::ref");
            }
            _mutable = &reference->get();
        }
        else if constexpr (std::same_as<value_type, std::any>)
        {
            if (auto reference = std::any_cast<std::reference_wrapper<std::any>>(&value))
            {
                _value = &reference->get();
            }
            else if (auto reference = std::any_cast<std::reference_wrapper<const std::any>>(&value))
            {
                _value = &reference->get();
            }
            else
            {
                _value = &value;
            }
        }
        else if (auto exact = std::any_cast<value_type>(&value))
        {
            _value = exact;
        }
        else if (auto reference = std::any_cast<std::reference_wrapper<value_type>>(&value))
        {
            _value = &reference->get();
        }
        else if (auto reference = std::any_cast<std::reference_wrapper<const value_type>>(&value))
        {
            _value = &reference->get();
        }
        else
        {
            _owned.emplace(vstd::any_cast<value_type>(value));
        }
    }

    decltype(auto) get()
    {
        if constexpr (std::is_lvalue_reference_v<T> && !std::is_const_v<std::remove_reference_t<T>>)
        {
            return *_mutable;
        }
        else if constexpr (std::is_lvalue_reference_v<T>)
        {
            return static_cast<const value_type&>(_owned ? *_owned : *_value);
        }
        else
        {
            return value_type(_owned ? std::move(*_owned) : *_value);
        }
    }
};
} // namespace detail
namespace detail
{
template <typename T>
concept MetaPropertyValue = !std::is_reference_v<T> && std::copy_constructible<T>;

template <typename Actual, typename Expected>
concept MetaReturnCompatible = (std::same_as<Expected, void> && std::same_as<Actual, void>) ||
                               (!std::same_as<Expected, void> && std::convertible_to<Actual, Expected>);
template <typename Function, typename ObjectType, typename ReturnType, typename... ArgumentTypes>
concept MetaCallable =
    std::copy_constructible<Function> && (std::copy_constructible<std::remove_cvref_t<ArgumentTypes>> && ...) &&
    (std::same_as<ReturnType, void> || std::copy_constructible<std::remove_cvref_t<ReturnType>>) &&
    std::invocable<Function&, ObjectType*, ArgumentTypes...> &&
    MetaReturnCompatible<std::invoke_result_t<Function&, ObjectType*, ArgumentTypes...>, ReturnType>;
template <typename Method, typename ObjectType, typename ReturnType, typename... ArgumentTypes>
concept MetaMemberMethod = std::is_member_function_pointer_v<std::decay_t<Method>> &&
                           MetaCallable<Method, ObjectType, ReturnType, ArgumentTypes...>;
template <typename Getter, typename ObjectType, typename PropertyType>
concept MetaGetter = MetaPropertyValue<PropertyType> && std::invocable<Getter, ObjectType*> &&
                     MetaReturnCompatible<std::invoke_result_t<Getter, ObjectType*>, PropertyType>;
template <typename Setter, typename ObjectType, typename PropertyType>
concept MetaSetter = MetaPropertyValue<PropertyType> && std::invocable<Setter, ObjectType*, PropertyType> &&
                     std::same_as<std::invoke_result_t<Setter, ObjectType*, PropertyType>, void>;
template <typename ObjectType, typename ReturnType = void, typename... ArgumentTypes> class method_impl : public method
{
    std::string _name;
    using result_type = std::remove_cvref_t<ReturnType>;
    std::function<result_type(ObjectType*, ArgumentTypes...)> _func;
    static void validate_arg_count(std::span<const std::any> args)
    {
        constexpr std::size_t expected_args = sizeof...(ArgumentTypes) + 1;
        if (args.size() != expected_args)
        {
            throw std::invalid_argument("vstd::meta: method argument count mismatch");
        }
    }
    static std::shared_ptr<ObjectType> object_from_args(std::span<const std::any> args)
    {
        auto object = vstd::any_cast<std::shared_ptr<ObjectType>>(args[0]);
        if (!object)
        {
            throw std::invalid_argument("vstd::meta: method object argument is null");
        }
        return object;
    }
    template <std::size_t... Indexes>
    std::any invoke_impl(std::span<const std::any> args, std::index_sequence<Indexes...>) const
    {
        auto object = object_from_args(args);
        std::tuple<meta_argument<ArgumentTypes>...> arguments{meta_argument<ArgumentTypes>(args[Indexes + 1])...};
        if constexpr (std::same_as<ReturnType, void>)
        {
            std::invoke(_func, object.get(), std::get<Indexes>(arguments).get()...);
            return std::any();
        }
        else
        {
            return std::any(std::invoke(_func, object.get(), std::get<Indexes>(arguments).get()...));
        }
    }

  public:
    template <typename Method>
        requires MetaMemberMethod<Method, ObjectType, ReturnType, ArgumentTypes...>
    method_impl(std::string name, Method method) : method_impl(std::move(name), method, true)
    {
    }

    template <typename Function>
        requires MetaCallable<Function, ObjectType, ReturnType, ArgumentTypes...>
    method_impl(std::string name, Function function, bool) : _name(std::move(name))
    {
        _func = [function = std::move(function)](ObjectType* object, ArgumentTypes... args) mutable -> result_type
        { return std::invoke(function, object, std::forward<ArgumentTypes>(args)...); };
    }
    std::shared_ptr<method> clone() const override
    {
        return std::make_shared<method_impl>(*this);
    }
    std::string name() const override
    {
        return _name;
    }
    method_signature signature() const override
    {
        return method_signature(_name, argument_types());
    }
    std::any invoke(const std::vector<std::any>& args) const override
    {
        return invoke_span(args);
    }
    std::any invoke_span(std::span<const std::any> args) const override
    {
        validate_arg_count(args);
        return invoke_impl(args, std::index_sequence_for<ArgumentTypes...>());
    }
    std::type_index object_type() const override
    {
        return std::type_index(typeid(ObjectType));
    }
    std::type_index return_type() const override
    {
        return std::type_index(typeid(ReturnType));
    }
    std::vector<std::type_index> argument_types() const override
    {
        return {std::type_index(typeid(detail::meta_value_t<ArgumentTypes>))...};
    }
};
template <typename ObjectType, typename PropertyType>
    requires MetaPropertyValue<PropertyType>
class property_impl : public property
{
    std::string _name;
    std::function<PropertyType(ObjectType*)> _getter;
    std::function<void(ObjectType*, PropertyType)> _setter;
    static std::shared_ptr<ObjectType> object_from_any(const std::any& object)
    {
        auto typed_object = vstd::any_cast<std::shared_ptr<ObjectType>>(object);
        if (!typed_object)
        {
            throw std::invalid_argument("vstd::meta: property object argument is null");
        }
        return typed_object;
    }

  public:
    template <typename Getter, typename Setter>
        requires MetaGetter<Getter, ObjectType, PropertyType> && MetaSetter<Setter, ObjectType, PropertyType>
    property_impl(std::string name, Getter getter, Setter setter) : _name(std::move(name))
    {
        _getter = [getter](ObjectType* object) -> PropertyType { return std::invoke(getter, object); };
        _setter = [setter](ObjectType* object, PropertyType value) { std::invoke(setter, object, std::move(value)); };
    }
    std::string name() const override
    {
        return _name;
    }
    std::any get(const std::any& object) const override
    {
        return _getter(object_from_any(object).get());
    }
    void set(const std::any& object, const std::any& value) override
    {
        _setter(object_from_any(object).get(), vstd::any_cast<PropertyType>(value));
    }
    void set(const std::any& object, std::any&& value) override
    {
        _setter(object_from_any(object).get(), vstd::any_cast<PropertyType>(std::move(value)));
    }
    std::type_index object_type() const override
    {
        return std::type_index(typeid(ObjectType));
    }
    std::type_index value_type() const override
    {
        return std::type_index(typeid(PropertyType));
    }
};
template <typename ObjectType, typename PropertyType>
    requires MetaPropertyValue<PropertyType>
class dynamic_property_impl : public property
{
    std::string _name;

    std::any& value_for(const std::shared_ptr<ObjectType>& receiver) const;

    template <typename Value> void replace(const std::any& object, Value&& value)
    {
        auto receiver = vstd::any_cast<std::shared_ptr<ObjectType>>(object);
        if (!receiver)
        {
            throw std::invalid_argument("vstd::meta: property object argument is null");
        }
        std::any replacement = vstd::any_cast<PropertyType>(std::forward<Value>(value));
        value_for(receiver).swap(replacement);
    }

  public:
    explicit dynamic_property_impl(std::string name) : _name(std::move(name)) {}
    std::shared_ptr<property> clone() const override
    {
        return std::make_shared<dynamic_property_impl>(*this);
    }
    std::string name() const override
    {
        return _name;
    }
    std::any get(const std::any& object) const override
    {
        return value_for(vstd::any_cast<std::shared_ptr<ObjectType>>(object));
    }
    void set(const std::any& object, const std::any& value) override
    {
        replace(object, value);
    }
    void set(const std::any& object, std::any&& value) override
    {
        replace(object, std::move(value));
    }
    std::type_index object_type() const override
    {
        return std::type_index(typeid(ObjectType));
    }
    std::type_index value_type() const override
    {
        return std::type_index(typeid(PropertyType));
    }
};
} // namespace detail
class meta
{
  public:
    class empty
    {
      public:
        static std::shared_ptr<vstd::meta> static_meta()
        {
            return nullptr;
        }
    };
    using index_type = std::unordered_map<std::string, std::shared_ptr<meta>>;
    static std::shared_ptr<const index_type> index()
    {
        std::lock_guard lock(index_mutex());
        return std::make_shared<const index_type>(mutable_index());
    }
    static std::shared_ptr<meta> find_type(const std::string& name)
    {
        std::lock_guard lock(index_mutex());
        const auto& index = mutable_index();
        const auto it = index.find(name);
        return it == index.end() ? nullptr : it->second;
    }

    static void register_type(const std::shared_ptr<meta>& value)
    {
        register_class<empty, empty>(value);
    }

    template <typename Derived, typename Super> static void register_class(const std::shared_ptr<meta>& value)
    {
        if (!value)
        {
            throw std::invalid_argument("vstd::meta: cannot register null metadata");
        }
        // Keep the name private until both conversion edges have been published.
        std::lock_guard lock(index_mutex());
        auto& index = mutable_index();
        auto [it, inserted] = index.try_emplace(value->_name, value);
        if (!inserted && it->second != value)
        {
            throw std::invalid_argument("vstd::meta: duplicate type name: " + value->_name);
        }
        if constexpr (!std::same_as<Super, empty>)
        {
            try
            {
                detail::registry().add_base<Derived, Super>();
            }
            catch (...)
            {
                if (inserted)
                {
                    index.erase(it);
                }
                throw;
            }
        }
    }

  private:
    static std::mutex& index_mutex()
    {
        static std::mutex mutex;
        return mutex;
    }
    static index_type& mutable_index()
    {
        static index_type index;
        return index;
    }
    template <typename ObjectType, typename PropertyType>
        requires detail::MetaPropertyValue<PropertyType>
    friend class detail::dynamic_property_impl;

    template <typename ObjectType> static auto& owner(ObjectType& object)
    {
        using Base = typename ObjectType::meta_base_type;
        if constexpr (std::same_as<Base, empty>)
        {
            return object._dynamic_state;
        }
        else
        {
            using Parent = std::conditional_t<std::is_const_v<ObjectType>, const Base, Base>;
            return owner(static_cast<Parent&>(object));
        }
    }
    template <typename ObjectType> static void validate_object(const std::shared_ptr<ObjectType>& object)
    {
        if (!object)
        {
            throw std::invalid_argument("vstd::meta: object argument is null");
        }
    }
    std::string _name;
    std::shared_ptr<const property_map> _props;
    std::shared_ptr<const method_map> _methods;
    std::shared_ptr<meta> _super;
    struct static_maps
    {
        std::shared_ptr<const property_map> properties;
        std::shared_ptr<const method_map> methods;
        bool operator==(const static_maps&) const = default;
    };
    struct static_cache
    {
        std::mutex mutex;
        static_maps parent;
        static_maps value;
    };
    std::shared_ptr<static_cache> _cache;
    static void _add_one(property_map& props, method_map&, std::shared_ptr<property> prop)
    {
        if (!prop || !props.emplace(prop->name(), std::move(prop)).second)
        {
            throw std::invalid_argument("vstd::meta: duplicate or null property registration");
        }
    }
    static void _add_one(property_map&, method_map& methods, std::shared_ptr<method> meth)
    {
        if (!meth || !methods.emplace(meth->signature(), std::move(meth)).second)
        {
            throw std::invalid_argument("vstd::meta: duplicate method signature (cv/ref overloads are not distinct)");
        }
    }
    static void _add_one(property_map&, method_map&, vstd::meta::empty) {}
    template <typename Descriptor>
    static void _add_owned(property_map& props, method_map& methods, Descriptor& descriptor)
    {
        if constexpr (requires { _add_one(props, methods, std::move(descriptor)); })
        {
            _add_one(props, methods, std::move(descriptor));
        }
        else
        {
            _add_one(props, methods, descriptor);
        }
    }
    template <typename Map, typename Key>
    typename Map::mapped_type _find_static(std::shared_ptr<const Map> meta::* member, const Key& key) const
    {
        for (auto current = this; current; current = current->_super.get())
        {
            if (const auto& map = current->*member)
            {
                if (auto it = map->find(key); it != map->end())
                {
                    return it->second;
                }
            }
        }
        return nullptr;
    }
    static_maps _static_maps() const
    {
        const auto cache = _cache;
        if (!cache)
        {
            static const static_maps empty{std::make_shared<const property_map>(),
                                           std::make_shared<const method_map>()};
            return empty;
        }
        auto parent = _super ? _super->_static_maps() : static_maps{};
        static_maps previous;
        static_maps previous_parent;
        static_maps result;
        {
            std::lock_guard lock(cache->mutex);
            if (!cache->value.properties || cache->parent != parent)
            {
                static_maps updated{_props, _methods};
                if (parent.properties)
                {
                    auto properties = std::make_shared<property_map>(*_props);
                    auto methods = std::make_shared<method_map>(*_methods);
                    properties->insert(parent.properties->begin(), parent.properties->end());
                    methods->insert(parent.methods->begin(), parent.methods->end());
                    updated = {std::move(properties), std::move(methods)};
                }
                previous = std::exchange(cache->value, std::move(updated));
                previous_parent = std::exchange(cache->parent, std::move(parent));
            }
            result = cache->value;
        }
        return result;
    }
    template <typename ObjectType>
    std::shared_ptr<property> _get_property_object(const std::shared_ptr<ObjectType>& ob, const std::string& name) const
    {
        auto prop = find_property(name, ob);
        if (!prop)
        {
            throw std::out_of_range("vstd::meta: property not found: " + name);
        }
        return prop;
    }
    template <typename ObjectType, typename ReturnType, typename... ArgumentTypes>
    std::shared_ptr<method> _get_method_object(const std::shared_ptr<ObjectType>& ob, const std::string& name) const
    {
        auto meth = find_method<ObjectType, ArgumentTypes...>(name, ob);
        if (!meth)
        {
            throw std::out_of_range("vstd::meta: method not found: " + name);
        }
        if (meth->return_type() != std::type_index(typeid(ReturnType)))
        {
            throw std::invalid_argument("vstd::meta: method return type mismatch: " + name);
        }
        return meth;
    }
    template <typename ObjectType, typename ReturnType, typename... ArgumentTypes, typename Function>
        requires detail::MetaCallable<Function, ObjectType, ReturnType, ArgumentTypes...>
    void _set_method_object(const std::shared_ptr<ObjectType>& ob, const std::string& name, Function function) const
    {
        auto meth = std::make_shared<vstd::detail::method_impl<ObjectType, ReturnType, ArgumentTypes...>>(
            name, std::move(function), true);
        validate_object(ob);
        owner(*ob).ensure().methods[meth->signature()] = std::move(meth);
    }
    template <typename ObjectType>
    std::shared_ptr<method> _find_method(detail::method_key signature, const std::shared_ptr<ObjectType>& ob) const
    {
        validate_object(ob);
        if (const auto* data = owner(*ob).get())
        {
            if (auto meth = data->methods.find(signature); meth != data->methods.end())
            {
                return meth->second;
            }
        }
        return _find_static(&meta::_methods, signature);
    }
    template <typename Map, typename DynamicMap>
    static detail::meta_snapshot<Map> _collect(const detail::dynamic_data* data,
                                               DynamicMap detail::dynamic_data::* member,
                                               std::shared_ptr<const Map> cached)
    {
        if (!data || (data->*member).empty())
        {
            return detail::meta_snapshot<Map>(std::move(cached));
        }
        return detail::meta_snapshot<Map>(data->*member, *cached);
    }
    template <typename ObjectType, typename PropertyType, typename ValueType>
    void _set_dynamic_property(const std::string& prop, const std::shared_ptr<ObjectType>& t, ValueType&& p) const
    {
        validate_object(t);
        std::any replacement(std::forward<ValueType>(p));
        auto& state = owner(*t);
        if (auto* data = state.get())
        {
            auto it = data->properties.find(prop);
            if (it != data->properties.end())
            {
                if (it->second.descriptor->value_type() != typeid(PropertyType))
                {
                    throw std::invalid_argument("vstd::meta: dynamic property type mismatch: " + prop);
                }
                it->second.value.swap(replacement);
                return;
            }
        }
        detail::dynamic_value initialized{
            std::make_shared<detail::dynamic_property_impl<ObjectType, PropertyType>>(prop), std::move(replacement)};
        state.ensure().properties.emplace(prop, std::move(initialized));
    }

  public:
    template <typename... Args>
    meta(std::string name, std::shared_ptr<meta> super, Args... props)
        : _name(std::move(name)), _super(std::move(super)), _cache(std::make_shared<static_cache>())
    {
        auto properties = std::make_shared<property_map>();
        auto methods = std::make_shared<method_map>();
        (_add_owned(*properties, *methods, props), ...);
        _props = std::move(properties);
        _methods = std::move(methods);
        _static_maps();
    }
    std::shared_ptr<meta> super() const
    {
        return _super;
    }
    std::string name() const
    {
        return _name;
    }
    bool inherits(const std::string& clas) const
    {
        return name() == clas || (_super && _super->inherits(clas));
    }
    template <typename ObjectType>
    static std::shared_ptr<property> find_dynamic_property(const std::string& name,
                                                           const std::shared_ptr<ObjectType>& ob)
    {
        validate_object(ob);
        if (const auto* data = owner(*ob).get())
        {
            if (auto prop = data->properties.find(name); prop != data->properties.end())
            {
                return prop->second.descriptor;
            }
        }
        return nullptr;
    }
    template <typename ObjectType>
    std::shared_ptr<property> find_property(const std::string& name, const std::shared_ptr<ObjectType>& ob) const
    {
        if (auto prop = find_dynamic_property(name, ob))
        {
            return prop;
        }
        return _find_static(&meta::_props, name);
    }
    template <typename ObjectType>
    std::shared_ptr<method> find_method(const method_signature& signature, const std::shared_ptr<ObjectType>& ob) const
    {
        return _find_method(signature, ob);
    }
    template <typename ObjectType, typename... ArgumentTypes>
    std::shared_ptr<method> find_method(const std::string& name, const std::shared_ptr<ObjectType>& ob) const
    {
        static const std::array<std::type_index, sizeof...(ArgumentTypes)> types{
            std::type_index(typeid(detail::meta_value_t<ArgumentTypes>))...};
        return _find_method({name, types}, ob);
    }
    template <typename ObjectType, typename PropertyType>
        requires detail::MetaPropertyValue<PropertyType>
    void set_dynamic_property(const std::string& prop, const std::shared_ptr<ObjectType>& t,
                              const PropertyType& p) const
    {
        _set_dynamic_property<ObjectType, PropertyType>(prop, t, p);
    }
    template <typename ObjectType, typename PropertyType>
        requires(detail::MetaPropertyValue<PropertyType> && !std::is_const_v<PropertyType>)
    void set_dynamic_property(const std::string& prop, const std::shared_ptr<ObjectType>& t, PropertyType&& p) const
    {
        _set_dynamic_property<ObjectType, PropertyType>(prop, t, std::move(p));
    }
    template <typename ObjectType, typename PropertyType>
    void set_property(const std::string& prop, const std::shared_ptr<ObjectType>& t, const PropertyType& p) const
    {
        _get_property_object(t, prop)->set(t, p);
    }
    template <typename ObjectType, typename PropertyType>
        requires(detail::MetaPropertyValue<PropertyType> && !std::is_const_v<PropertyType>)
    void set_property(const std::string& prop, const std::shared_ptr<ObjectType>& t, PropertyType&& p) const
    {
        _get_property_object(t, prop)->set(t, std::move(p));
    }
    template <typename ReturnType, typename ObjectType, typename... ArgumentTypes>
        requires(!std::is_reference_v<ReturnType>)
    ReturnType invoke_method(const std::string& name, const std::shared_ptr<ObjectType>& t, ArgumentTypes... args) const
    {
        const auto meth = _get_method_object<ObjectType, ReturnType, ArgumentTypes...>(t, name);
        const std::array<std::any, sizeof...(ArgumentTypes) + 1> arguments{
            std::any(t), std::any(std::forward<ArgumentTypes>(args))...};
        auto result = meth->invoke_span(arguments);
        if constexpr (!std::same_as<ReturnType, void>)
        {
            return vstd::any_cast<ReturnType>(std::move(result));
        }
    }
    template <typename ObjectType, typename PropertyType>
        requires(!std::is_reference_v<PropertyType>)
    PropertyType get_property(const std::string& prop, const std::shared_ptr<ObjectType>& t) const
    {
        return vstd::any_cast<PropertyType>(_get_property_object(t, prop)->get(t));
    }
    template <typename ObjectType, typename ReturnType, typename... ArgumentTypes, typename Function>
        requires detail::MetaCallable<Function, ObjectType, ReturnType, ArgumentTypes...>
    void set_method(const std::string& method, const std::shared_ptr<ObjectType>& t, Function function) const
    {
        _set_method_object<ObjectType, ReturnType, ArgumentTypes...>(t, method, std::move(function));
    }
    template <typename ObjectType>
    std::type_index get_property_type(const std::shared_ptr<ObjectType>& ob, const std::string& name) const
    {
        auto prop = find_property(name, ob);
        return prop ? prop->value_type() : std::type_index(typeid(void));
    }
    template <typename ObjectType>
    std::shared_ptr<std::set<std::shared_ptr<vstd::property>>> properties(const std::shared_ptr<ObjectType>& ob) const
    {
        auto props = std::make_shared<std::set<std::shared_ptr<vstd::property>>>();
        for_all_properties(ob, [&](const auto& item) { props->insert(item); });
        return props;
    }
    template <typename ObjectType, typename PropertyCallback>
    void for_properties(const std::shared_ptr<ObjectType>& ob, PropertyCallback propertyCallback) const
    {
        validate_object(ob);
        const auto collected = _collect(owner(*ob).get(), &detail::dynamic_data::properties, _static_maps().properties);
        for (const auto& [name, property] : collected.values())
        {
            if (propertyCallback(property))
            {
                return;
            }
        }
    }
    template <typename ObjectType, typename PropertyCallback>
    void for_all_properties(const std::shared_ptr<ObjectType>& ob, PropertyCallback propertyCallback) const
    {
        for_properties(ob,
                       [&](auto prop)
                       {
                           propertyCallback(prop);
                           return false;
                       });
    }
    template <typename ObjectType>
    bool has_property(const std::string& name, const std::shared_ptr<ObjectType>& ob) const
    {
        return static_cast<bool>(find_property(name, ob));
    }
    template <typename ObjectType>
    std::shared_ptr<std::set<std::shared_ptr<vstd::method>>> methods(const std::shared_ptr<ObjectType>& ob) const
    {
        auto meths = std::make_shared<std::set<std::shared_ptr<vstd::method>>>();
        for_all_methods(ob, [&](const auto& item) { meths->insert(item); });
        return meths;
    }
    template <typename ObjectType, typename MethodCallback>
    void for_methods(const std::shared_ptr<ObjectType>& ob, MethodCallback methodCallback) const
    {
        validate_object(ob);
        const auto collected = _collect(owner(*ob).get(), &detail::dynamic_data::methods, _static_maps().methods);
        for (const auto& [signature, method] : collected.values())
        {
            if (methodCallback(method))
            {
                return;
            }
        }
    }
    template <typename ObjectType, typename MethodCallback>
    void for_all_methods(const std::shared_ptr<ObjectType>& ob, MethodCallback methodCallback) const
    {
        for_methods(ob,
                    [&](auto method)
                    {
                        methodCallback(method);
                        return false;
                    });
    }
    template <typename ObjectType>
    bool has_method(const method_signature& signature, const std::shared_ptr<ObjectType>& ob) const
    {
        return static_cast<bool>(find_method(signature, ob));
    }
    template <typename ObjectType, typename... ArgumentTypes>
    bool has_method(const std::string& name, const std::shared_ptr<ObjectType>& ob) const
    {
        return static_cast<bool>(find_method<ObjectType, ArgumentTypes...>(name, ob));
    }
};
namespace detail
{
template <typename ObjectType, typename PropertyType>
    requires MetaPropertyValue<PropertyType>
std::any& dynamic_property_impl<ObjectType, PropertyType>::value_for(const std::shared_ptr<ObjectType>& receiver) const
{
    meta::validate_object(receiver);
    if (auto* data = meta::owner(*receiver).get())
    {
        if (auto it = data->properties.find(_name); it != data->properties.end())
        {
            if (it->second.descriptor->value_type() != typeid(PropertyType))
            {
                throw std::invalid_argument("vstd::meta: dynamic property type mismatch: " + _name);
            }
            return it->second.value;
        }
    }
    throw std::out_of_range("vstd::meta: dynamic property not found: " + _name);
}
} // namespace detail
} // namespace vstd
#if defined(_MSC_VER)
#define VSTD_META_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define VSTD_META_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif
#define V_META_NAMED(CLASS, SUPER, META_NAME, ...)                                                                     \
  private:                                                                                                             \
    friend class vstd::meta;                                                                                           \
    [[maybe_unused]] VSTD_META_NO_UNIQUE_ADDRESS                                                                       \
        std::conditional_t<std::same_as<SUPER, vstd::meta::empty>, vstd::detail::dynamic_owner,                        \
                           vstd::detail::inherited_storage<CLASS>> _dynamic_state;                                     \
                                                                                                                       \
  public:                                                                                                              \
    using meta_type = CLASS;                                                                                           \
    using meta_base_type = SUPER;                                                                                      \
    static std::shared_ptr<vstd::meta> static_meta()                                                                   \
    {                                                                                                                  \
        static std::shared_ptr<vstd::meta> _static_meta = []                                                           \
        {                                                                                                              \
            auto result = std::make_shared<vstd::meta>(META_NAME, SUPER::static_meta() __VA_OPT__(, ) __VA_ARGS__);    \
            vstd::meta::register_class<CLASS, SUPER>(result);                                                          \
            return result;                                                                                             \
        }();                                                                                                           \
        return _static_meta;                                                                                           \
    }                                                                                                                  \
    virtual std::shared_ptr<vstd::meta> meta()                                                                         \
    {                                                                                                                  \
        return static_meta();                                                                                          \
    }                                                                                                                  \
    virtual std::shared_ptr<const vstd::meta> meta() const                                                             \
    {                                                                                                                  \
        return static_meta();                                                                                          \
    }                                                                                                                  \
                                                                                                                       \
  private:
#define V_META(CLASS, SUPER, ...) V_META_NAMED(CLASS, SUPER, V_STRING(CLASS) __VA_OPT__(, ) __VA_ARGS__)

namespace vstd::detail
{
template <typename Object, typename Result = void, typename... Args> struct member_selector
{
    using mutable_method = Result (Object::*)(Args...);
    using const_method = Result (Object::*)(Args...) const;
    static constexpr mutable_method select(mutable_method method)
    {
        return method;
    }
    template <typename = void> static constexpr const_method select(const_method method)
    {
        return method;
    }
};
} // namespace vstd::detail
#define VSTD_META_MEMBER(CLASS, NAME, ...)                                                                             \
    []<typename MetaClass = CLASS>()                                                                                   \
    {                                                                                                                  \
        if constexpr (requires { &MetaClass::NAME; })                                                                  \
        {                                                                                                              \
            return &MetaClass::NAME;                                                                                   \
        }                                                                                                              \
        else                                                                                                           \
        {                                                                                                              \
            return vstd::detail::member_selector<MetaClass __VA_OPT__(, ) __VA_ARGS__>::select(&MetaClass::NAME);      \
        }                                                                                                              \
    }()
#define V_METHOD(CLASS, NAME, ...)                                                                                     \
    std::make_shared<vstd::detail::method_impl<CLASS __VA_OPT__(, ) __VA_ARGS__>>(                                     \
        V_STRING(NAME), VSTD_META_MEMBER(CLASS, NAME __VA_OPT__(, ) __VA_ARGS__))
#define V_PROPERTY(CLASS, TYPE, NAME, GETTER, SETTER)                                                                  \
    std::make_shared<vstd::detail::property_impl<CLASS, TYPE>>(V_STRING(NAME), VSTD_META_MEMBER(CLASS, GETTER, TYPE),  \
                                                               VSTD_META_MEMBER(CLASS, SETTER, void, TYPE)),           \
        V_METHOD(CLASS, GETTER, TYPE), V_METHOD(CLASS, SETTER, void, TYPE)
