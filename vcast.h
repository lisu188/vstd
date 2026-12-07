/*
 * MIT License
 *
 * Copyright (c) 2019 Andrzej Lis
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

#include "vdefines.h"
#include "vtraits.h"
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>

namespace vstd
{
template <typename T, typename U>
T cast(U ptr, typename vstd::disable_if<vstd::is_shared_ptr<T>::value>::type* = 0,
       typename vstd::disable_if<vstd::is_shared_ptr<U>::value>::type* = 0,
       typename vstd::disable_if<vstd::is_container<T>::value>::type* = 0,
       typename vstd::disable_if<vstd::is_range<U>::value>::type* = 0,
       typename vstd::disable_if<vstd::is_pair<T>::value>::type* = 0,
       typename vstd::disable_if<vstd::is_pair<U>::value>::type* = 0)
{
    return ptr;
}

template <typename T, typename U>
std::shared_ptr<T> cast(U ptr, typename vstd::disable_if<vstd::is_shared_ptr<T>::value>::type* = 0,
                        typename vstd::enable_if<vstd::is_shared_ptr<U>::value>::type* = 0)
{
    return std::dynamic_pointer_cast<T>(std::forward<U>(ptr));
}

template <typename T, typename U>
T cast(U ptr, typename vstd::enable_if<vstd::is_shared_ptr<T>::value>::type* = 0,
       typename vstd::enable_if<vstd::is_shared_ptr<U>::value>::type* = 0)
{
    return cast<typename T::element_type>(std::forward<U>(ptr));
}

template <typename T, typename U>
T cast(U ptr, typename std::enable_if<vstd::is_pair<T>::value>::type* = 0,
       typename std::enable_if<vstd::is_pair<U>::value>::type* = 0)
{
    if constexpr (std::is_reference_v<U> || std::is_reference_v<typename std::remove_reference_t<U>::first_type> ||
                  std::is_reference_v<typename std::remove_reference_t<U>::second_type>)
    {
        return std::make_pair(cast<typename T::first_type>(ptr.first), cast<typename T::second_type>(ptr.second));
    }
    else
    {
        return std::make_pair(cast<typename T::first_type>(std::move_if_noexcept(ptr.first)),
                              cast<typename T::second_type>(std::move_if_noexcept(ptr.second)));
    }
}

template <typename T, typename U>
T cast(const U& c, typename std::enable_if<vstd::is_container<T>::value>::type* = 0,
       typename std::enable_if<vstd::is_range<std::remove_cvref_t<U>>::value ||
                               (!vstd::is_same_clear<U, std::string>::value &&
                                std::ranges::range<std::remove_cvref_t<U>>)>::type* = 0)
{
    auto convert = [](auto& source)
    {
        T t;
        for (auto&& x : source)
        {
            t.insert(cast<typename T::value_type>(std::forward<decltype(x)>(x)));
        }
        return t;
    };
    if constexpr (std::ranges::range<const U>)
    {
        return convert(c);
    }
    else
    {
        auto owned = c;
        return convert(owned);
    }
}

template <typename T, typename U>
    requires(!std::is_lvalue_reference_v<U>)
T cast(U&& c, typename std::enable_if<vstd::is_container<T>::value>::type* = 0,
       typename std::enable_if<vstd::is_range<std::remove_cvref_t<U>>::value ||
                               (!vstd::is_same_clear<U, std::string>::value &&
                                std::ranges::range<std::remove_cvref_t<U>>)>::type* = 0)
{
    if constexpr (std::is_move_constructible_v<U>)
    {
        auto owned = std::forward<U>(c);
        T t;
        for (auto&& x : owned)
        {
            t.insert(cast<typename T::value_type>(std::forward<decltype(x)>(x)));
        }
        return t;
    }
    else
    {
        return cast<T>(static_cast<const U&>(c));
    }
}
} // namespace vstd
