/*
 * MIT License
 * Copyright (c) 2019-2026 Andrzej Lis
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

#include "vcast.h"
#include <algorithm>
#include <any>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <shared_mutex>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vstd
{
namespace detail
{
struct any_key_hash
{
    std::size_t operator()(const std::pair<std::type_index, std::type_index>& key) const noexcept
    {
        const auto seed = key.first.hash_code();
        return seed ^ (key.second.hash_code() + 0x9e3779b9 + (seed << 6) + (seed >> 2));
    }
};

// An incompatible non-null object must never be treated as an intentional null payload.
struct incompatible_pointer : std::bad_any_cast
{
    const char* what() const noexcept override
    {
        return "vstd::any_cast: incompatible object type";
    }
};

template <typename T, typename U> T checked_cast(const U& source)
{
    if constexpr (is_shared_ptr<T>::value && is_shared_ptr<U>::value)
    {
        auto result = vstd::cast<T>(source);
        if (source && !result)
        {
            throw incompatible_pointer();
        }
        return result;
    }
    else if constexpr (is_pair<T>::value && is_pair<U>::value)
    {
        return T(checked_cast<typename T::first_type>(source.first),
                 checked_cast<typename T::second_type>(source.second));
    }
    else if constexpr (is_container<T>::value && std::ranges::range<U>)
    {
        auto convert = [](auto& entries)
        {
            T result;
            for (auto&& entry : entries)
            {
                result.insert(checked_cast<typename T::value_type>(entry));
            }
            return result;
        };
        if constexpr (std::ranges::range<const U>)
        {
            return convert(source);
        }
        else
        {
            auto owned = source;
            return convert(owned);
        }
    }
    else
    {
        return vstd::cast<T>(source);
    }
}

template <typename T, typename U> std::any convert_any(const std::any& source)
{
    return std::any(checked_cast<T>(std::any_cast<const U&>(source)));
}

class any_registry
{
  public:
    using converter = std::any (*)(const std::any&);

  private:
    using key_type = std::pair<std::type_index, std::type_index>;
    struct step
    {
        std::type_index type;
        converter convert;
    };
    using path_type = std::vector<step>;
    using path_ptr = std::shared_ptr<const path_type>;
    std::unordered_map<std::type_index, std::unordered_map<std::type_index, converter>> _edges;
    mutable std::unordered_map<key_type, path_ptr, any_key_hash> _paths;
    mutable std::shared_mutex _mutex;

    // The caller holds the registry lock. Store one predecessor per type, not a path per queue entry.
    path_ptr search(std::type_index target, std::type_index source, const std::vector<std::type_index>& excluded) const
    {
        std::vector<std::type_index> queue{source};
        std::unordered_map<std::type_index, step> previous;
        for (std::size_t i = 0; i < queue.size(); ++i)
        {
            const auto current = queue[i];
            const auto edges = _edges.find(current);
            if (edges == _edges.end())
            {
                continue;
            }
            for (const auto& [next, function] : edges->second)
            {
                if (next == source || std::find(excluded.begin(), excluded.end(), next) != excluded.end() ||
                    !previous.emplace(next, step{current, function}).second)
                {
                    continue;
                }
                if (next == target)
                {
                    auto result = std::make_shared<path_type>();
                    for (auto type = target; type != source;)
                    {
                        const auto& edge = previous.at(type);
                        result->push_back({type, edge.convert});
                        type = edge.type;
                    }
                    std::reverse(result->begin(), result->end());
                    return result;
                }
                queue.push_back(next);
            }
        }
        throw std::bad_any_cast();
    }

    path_ptr composed_path(std::type_index target, std::type_index source) const
    {
        std::unique_lock lock(_mutex);
        const key_type key{target, source};
        if (auto found = _paths.find(key); found != _paths.end())
        {
            return found->second;
        }
        auto path = search(target, source, {});
        _paths.emplace(key, path);
        return path;
    }

  public:
    void add(std::type_index target, std::type_index source, converter function)
    {
        std::unique_lock lock(_mutex);
        _edges[source].insert_or_assign(target, function);
        _paths.clear();
    }

    template <typename Derived, typename Base> void add_base()
    {
        using D = std::shared_ptr<Derived>;
        using B = std::shared_ptr<Base>;
        std::unique_lock lock(_mutex);
        auto& up = _edges[typeid(D)];
        auto& down = _edges[typeid(B)];
        auto [it, inserted] = up.try_emplace(typeid(B), &convert_any<B, D>);
        try
        {
            down.try_emplace(typeid(D), &convert_any<D, B>);
        }
        catch (...)
        {
            if (inserted)
            {
                up.erase(it);
            }
            throw;
        }
        _paths.clear();
    }

    std::any convert(std::type_index target, const std::any& value) const
    {
        const std::type_index source = value.type();
        converter direct = nullptr;
        path_ptr path;
        {
            std::shared_lock lock(_mutex);
            if (auto edges = _edges.find(source); edges != _edges.end())
            {
                if (auto found = edges->second.find(target); found != edges->second.end())
                {
                    direct = found->second;
                }
            }
            if (!direct)
            {
                if (auto found = _paths.find({target, source}); found != _paths.end())
                {
                    path = found->second;
                }
            }
        }
        if (direct)
        {
            return direct(value);
        }
        if (!path)
        {
            path = composed_path(target, source);
        }

        // A shorter path can narrow through a subclass the actual object does not implement.
        // Exclude that intermediate type for this payload only. Never cache a value-dependent choice.
        std::optional<std::vector<std::type_index>> excluded;
        for (;;)
        {
            std::any converted;
            const auto* input = &value;
            for (const auto& edge : *path)
            {
                try
                {
                    converted = edge.convert(*input);
                }
                catch (const incompatible_pointer&)
                {
                    if (edge.type == target)
                    {
                        throw;
                    }
                    if (!excluded)
                    {
                        excluded.emplace();
                    }
                    excluded->push_back(edge.type);
                    break;
                }
                if (edge.type == target)
                {
                    return converted;
                }
                input = &converted;
            }
            std::shared_lock lock(_mutex);
            path = search(target, source, *excluded);
        }
    }
};

template <typename T = void> any_registry& registry()
{
    static any_registry value;
    return value;
}
} // namespace detail

template <typename T>
    requires(!std::is_reference_v<T>)
T any_cast(const std::any& value)
{
    if constexpr (std::is_same_v<std::remove_cv_t<T>, std::any>)
    {
        return value;
    }
    else
    {
        if (auto exact = std::any_cast<std::remove_cv_t<T>>(&value))
        {
            return *exact;
        }
        return std::any_cast<T>(detail::registry().convert(typeid(T), value));
    }
}

template <typename T>
    requires(!std::is_reference_v<T>)
T any_cast(std::any&& value)
{
    if constexpr (std::is_same_v<std::remove_cv_t<T>, std::any>)
    {
        return std::move(value);
    }
    else
    {
        if (auto exact = std::any_cast<std::remove_cv_t<T>>(&value))
        {
            return std::move(*exact);
        }
        return std::any_cast<T>(detail::registry().convert(typeid(T), value));
    }
}

template <typename T>
    requires(std::is_lvalue_reference_v<T>)
T any_cast(std::any& value)
{
    return std::any_cast<T>(value);
}

template <typename T>
    requires(std::is_lvalue_reference_v<T> && std::is_const_v<std::remove_reference_t<T>>)
T any_cast(const std::any& value)
{
    return std::any_cast<T>(value);
}

template <typename T>
    requires(std::is_reference_v<T>)
T any_cast(std::any&&) = delete("a reference into a temporary std::any would dangle");

template <typename T>
    requires(std::is_reference_v<T>)
T any_cast(const std::any&&) = delete("a reference into a temporary std::any would dangle");

template <typename T, typename U> void register_any_type()
{
    static_assert(!std::is_reference_v<T> && !std::is_reference_v<U>, "any conversions must own their values");
    detail::registry().add(typeid(T), typeid(U), &detail::convert_any<T, U>);
}
} // namespace vstd
