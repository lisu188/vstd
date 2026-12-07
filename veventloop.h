/*
 * MIT License
 *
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

#include "vmove_only_function.h"

#if !defined(SDL_MAJOR_VERSION)
#if defined(VSTD_USE_SDL3)
#include <SDL3/SDL.h>
#elif __has_include(<SDL2/SDL.h>)
#include <SDL2/SDL.h>
#elif __has_include(<SDL.h>)
#include <SDL.h>
#elif __has_include(<SDL3/SDL.h>)
#include <SDL3/SDL.h>
#endif
#endif

#ifdef SDL_h_

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace vstd
{
template <typename T = void> class event_loop : public std::enable_shared_from_this<event_loop<T>>
{
    using clock = std::chrono::steady_clock;

#if SDL_MAJOR_VERSION >= 3
    static constexpr Uint32 invalidUserEvent = 0;
    static constexpr Uint32 quitEvent = SDL_EVENT_QUIT;
#else
    static constexpr Uint32 invalidUserEvent = static_cast<Uint32>(-1);
    static constexpr Uint32 quitEvent = SDL_QUIT;
#endif

    struct delayed_task
    {
        clock::time_point due;
        std::size_t id;
        std::shared_ptr<vstd::move_only_function<void()>> function;
        std::shared_ptr<std::atomic_bool> cancelled;
    };

    struct delayed_state
    {
        std::mutex mutex;
        std::map<std::pair<clock::time_point, std::size_t>, delayed_task> queue;
    };

    struct conditional_task
    {
        std::size_t id;
        std::function<bool()> predicate;
        std::shared_ptr<vstd::move_only_function<void()>> function;
        std::shared_ptr<std::atomic_bool> cancelled;
        std::atomic_bool evaluating{false};

        conditional_task(std::size_t id, std::function<bool()> predicate, vstd::move_only_function<void()> function,
                         std::shared_ptr<std::atomic_bool> cancelled)
            : id(id), predicate(std::move(predicate)),
              function(std::make_shared<vstd::move_only_function<void()>>(std::move(function))),
              cancelled(std::move(cancelled))
        {
        }
    };

    struct PostedTask
    {
        std::size_t id;
        vstd::move_only_function<void()> function;
    };

    template <typename Function> struct RegisteredCallback
    {
        std::size_t id;
        Function function;
        std::atomic_bool cancelled{false};

        RegisteredCallback(std::size_t id, Function function) : id(id), function(std::move(function)) {}
    };

    using frame_callback = RegisteredCallback<std::function<void(int)>>;
    using event_callback = RegisteredCallback<std::function<bool(SDL_Event*)>>;

  public:
    class connection
    {
      public:
        connection() = default;
        explicit connection(std::function<void()> disconnect) : disconnectFunction(std::move(disconnect)) {}
        connection(const connection&) = delete;
        connection& operator=(const connection&) = delete;
        connection(connection&& other) noexcept : disconnectFunction(std::move(other.disconnectFunction)) {}
        connection& operator=(connection&& other) noexcept
        {
            if (this != &other)
            {
                reset();
                disconnectFunction = std::move(other.disconnectFunction);
            }
            return *this;
        }
        ~connection()
        {
            reset();
        }

        void reset()
        {
            if (disconnectFunction)
            {
                auto disconnect = std::move(disconnectFunction);
                disconnect();
            }
        }

        void release()
        {
            disconnectFunction = {};
        }

        explicit operator bool() const
        {
            return static_cast<bool>(disconnectFunction);
        }

      private:
        std::function<void()> disconnectFunction;
    };

    static std::shared_ptr<event_loop> instance()
    {
        static std::shared_ptr<event_loop> loop = std::make_shared<event_loop>();
        return loop;
    }

    bool invoke(vstd::move_only_function<void()> function)
    {
        try
        {
            {
                std::lock_guard lock(taskMutex);
                taskQueue.push({nextPostedTaskId++, std::move(function)});
            }
            wake();
            return true;
        }
        catch (...)
        {
            reportException(std::current_exception());
            return false;
        }
    }

    void invoke_when(const std::function<bool()>& predicate, vstd::move_only_function<void()> function)
    {
        scheduleWhen(predicate, std::move(function)).release();
    }

    connection scheduleWhen(const std::function<bool()>& predicate, vstd::move_only_function<void()> function)
    {
        const auto id = nextId.fetch_add(1, std::memory_order_relaxed);
        auto cancelled = std::make_shared<std::atomic_bool>(false);
        {
            std::lock_guard lock(conditionalMutex);
            conditionalQueue.push_back(
                std::make_shared<conditional_task>(id, predicate, std::move(function), cancelled));
        }
        wake();
        return connection([cancelled]() { cancelled->store(true, std::memory_order_relaxed); });
    }

    void await(const std::function<void()>& function)
    {
        if (isMainThread())
        {
            function();
            return;
        }

        std::mutex waitMutex;
        std::condition_variable waitCondition;
        std::unique_lock waitLock(waitMutex);
        bool completed = false;
        std::exception_ptr error;
        if (!invoke(
                [&]()
                {
                    try
                    {
                        function();
                    }
                    catch (...)
                    {
                        error = std::current_exception();
                    }
                    {
                        std::lock_guard completionLock(waitMutex);
                        completed = true;
                    }
                    waitCondition.notify_all();
                }))
        {
            throw std::runtime_error("failed to schedule event-loop task");
        }
        waitCondition.wait(waitLock, [&]() { return completed; });
        if (error)
        {
            std::rethrow_exception(error);
        }
    }

    void delay(int milliseconds, vstd::move_only_function<void()> function)
    {
        scheduleAfter(milliseconds, std::move(function)).release();
    }

    connection scheduleAfter(int milliseconds, vstd::move_only_function<void()> function)
    {
        const auto id = nextId.fetch_add(1, std::memory_order_relaxed);
        auto cancelled = std::make_shared<std::atomic_bool>(false);
        const auto due = clock::now() + std::chrono::milliseconds(std::max(milliseconds, 0));
        {
            std::lock_guard lock(delays->mutex);
            delays->queue.emplace(std::make_pair(due, id),
                                  delayed_task{due, id,
                                               std::make_shared<vstd::move_only_function<void()>>(std::move(function)),
                                               cancelled});
        }
        wake();
        std::weak_ptr<delayed_state> weak_delays = delays;
        return connection(
            [cancelled, weak_delays, due, id]()
            {
                cancelled->store(true, std::memory_order_relaxed);
                if (auto state = weak_delays.lock())
                {
                    typename decltype(state->queue)::node_type retired;
                    {
                        std::lock_guard lock(state->mutex);
                        retired = state->queue.extract({due, id});
                    }
                }
            });
    }

    connection connectFrameCallback(const std::function<void(int)>& function)
    {
        const auto id = nextId.fetch_add(1, std::memory_order_relaxed);
        auto callback = std::make_shared<frame_callback>(id, function);
        {
            std::lock_guard lock(callbackMutex);
            frameCallbackList.push_back(callback);
        }
        std::weak_ptr<event_loop> weakLoop = this->weak_from_this();
        std::weak_ptr<frame_callback> weakCallback = callback;
        return connection(
            [weakLoop, weakCallback, id]()
            {
                if (auto callback = weakCallback.lock())
                {
                    callback->cancelled.store(true, std::memory_order_release);
                }
                if (auto loop = weakLoop.lock())
                {
                    loop->removeFrameCallback(id);
                }
            });
    }

    void registerFrameCallback(const std::function<void(int)>& function)
    {
        connectFrameCallback(function).release();
    }

    connection connectEventCallback(const std::function<bool(SDL_Event*)>& function)
    {
        const auto id = nextId.fetch_add(1, std::memory_order_relaxed);
        auto callback = std::make_shared<event_callback>(id, function);
        {
            std::lock_guard lock(callbackMutex);
            eventCallbackList.push_back(callback);
        }
        std::weak_ptr<event_loop> weakLoop = this->weak_from_this();
        std::weak_ptr<event_callback> weakCallback = callback;
        return connection(
            [weakLoop, weakCallback, id]()
            {
                if (auto callback = weakCallback.lock())
                {
                    callback->cancelled.store(true, std::memory_order_release);
                }
                if (auto loop = weakLoop.lock())
                {
                    loop->removeEventCallback(id);
                }
            });
    }

    void registerEventCallback(const std::function<bool(SDL_Event*)>& function)
    {
        connectEventCallback(function).release();
    }

    std::size_t runPostedTasks()
    {
        return drainPostedTasks();
    }

    std::size_t runReady()
    {
        std::size_t processed = 0;
        processed += runPostedTasks();
        processed += pollEvents();
        processed += processConditions();
        processed += processDelays();
        return processed;
    }

    std::size_t runUntilIdle(std::size_t maxIterations = 1000)
    {
        std::size_t total = 0;
        for (std::size_t iteration = 0; iteration < maxIterations; ++iteration)
        {
            const auto processed = runReady();
            total += processed;
            if (processed == 0)
            {
                break;
            }
        }
        return total;
    }

    bool runFrame()
    {
        runReady();
        if (quitRequested())
        {
            return false;
        }

        const int frameTime = static_cast<int>(SDL_GetTicks());
        std::vector<std::shared_ptr<frame_callback>> callbacks;
        {
            std::lock_guard lock(callbackMutex);
            callbacks.assign(frameCallbackList.begin(), frameCallbackList.end());
        }
        for (auto& callback : callbacks)
        {
            if (!callback->cancelled.load(std::memory_order_acquire))
            {
                safeInvoke([&]() { callback->function(frameTime); });
            }
        }

        const auto now = clock::now();
        const auto desiredFrameTime = std::chrono::milliseconds(1000 / getFps());
        const auto actualFrameTime = now - lastFrameTime;
        if (actualFrameTime < desiredFrameTime)
        {
            std::this_thread::sleep_for(desiredFrameTime - actualFrameTime);
        }
        lastFrameTime = clock::now();
        return !quitRequested();
    }

    bool run()
    {
        return runFrame();
    }

    bool hasReadyWork() const
    {
        {
            std::lock_guard lock(taskMutex);
            if (!taskQueue.empty())
            {
                return true;
            }
        }
        {
            std::lock_guard lock(delays->mutex);
            if (!delays->queue.empty() && delays->queue.begin()->second.due <= clock::now())
            {
                return true;
            }
        }
        return false;
    }

    std::size_t getPendingTaskCount() const
    {
        std::lock_guard lock(taskMutex);
        return taskQueue.size();
    }

    std::size_t getConditionalTaskCount() const
    {
        std::lock_guard lock(conditionalMutex);
        return conditionalQueue.size();
    }

    std::size_t getDelayedTaskCount() const
    {
        std::lock_guard lock(delays->mutex);
        return delays->queue.size();
    }

    std::size_t getFrameCallbackCount() const
    {
        std::lock_guard lock(callbackMutex);
        return frameCallbackList.size();
    }

    std::size_t getEventCallbackCount() const
    {
        std::lock_guard lock(callbackMutex);
        return eventCallbackList.size();
    }

    bool quitRequested() const
    {
        return quit.load(std::memory_order_relaxed);
    }

    void resetQuit()
    {
        quit.store(false, std::memory_order_relaxed);
    }

    void bindToCurrentThread()
    {
        mainThreadId = std::this_thread::get_id();
    }

    bool isMainThread() const
    {
        return std::this_thread::get_id() == mainThreadId;
    }

    void setExceptionHandler(std::function<void(std::exception_ptr)> handler)
    {
        std::lock_guard lock(exceptionMutex);
        exceptionHandler = std::move(handler);
    }

    event_loop()
    {
        mainThreadId = std::this_thread::get_id();
        lastFrameTime = clock::now();
        ownsEventsSubsystem = SDL_WasInit(SDL_INIT_EVENTS) == 0;
        if (ownsEventsSubsystem)
        {
#if SDL_MAJOR_VERSION >= 3
            const bool initialized = SDL_InitSubSystem(SDL_INIT_EVENTS);
#else
            const bool initialized = SDL_InitSubSystem(SDL_INIT_EVENTS) == 0;
#endif
            if (!initialized)
            {
                throw std::runtime_error(SDL_GetError());
            }
        }
        // SDL's Windows tick initialization publishes its started flag before the frequency.
        // Finish it on the loop owner before worker posts and event polling can race that first call.
        (void)SDL_GetTicks();
        callFunctionEvent = SDL_RegisterEvents(1);
    }

    ~event_loop()
    {
        if (ownsEventsSubsystem)
        {
            SDL_QuitSubSystem(SDL_INIT_EVENTS);
        }
    }

    int getFps() const
    {
        return fps.load(std::memory_order_relaxed);
    }

    void setFps(int value)
    {
        if (value <= 0)
        {
            throw std::invalid_argument("event-loop fps must be positive");
        }
        fps.store(value, std::memory_order_relaxed);
    }

  private:
    void wake()
    {
        if (callFunctionEvent == invalidUserEvent || wakePending.exchange(true, std::memory_order_relaxed))
        {
            return;
        }
        SDL_Event event;
        SDL_zero(event);
        event.type = callFunctionEvent;
        if (SDL_PushEvent(&event) != 1)
        {
            wakePending.store(false, std::memory_order_relaxed);
        }
    }

    std::size_t drainPostedTasks()
    {
        std::size_t lastTaskId;
        {
            std::lock_guard lock(taskMutex);
            if (taskQueue.empty())
            {
                return 0;
            }
            lastTaskId = taskQueue.back().id;
        }
        wakePending.store(false, std::memory_order_relaxed);

        std::size_t processed = 0;
        while (true)
        {
            vstd::move_only_function<void()> function;
            {
                std::lock_guard lock(taskMutex);
                if (taskQueue.empty() || taskQueue.front().id > lastTaskId)
                {
                    break;
                }
                function = std::move(taskQueue.front().function);
                taskQueue.pop();
            }
            safeInvoke(function);
            ++processed;
        }
        return processed;
    }

    std::size_t pollEvents()
    {
        std::size_t processed = 0;
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ++processed;
            if (event.type == quitEvent)
            {
                quit.store(true, std::memory_order_relaxed);
                continue;
            }
            if (event.type == callFunctionEvent)
            {
                continue;
            }

            std::vector<std::shared_ptr<event_callback>> callbacks;
            {
                std::lock_guard lock(callbackMutex);
                callbacks.assign(eventCallbackList.begin(), eventCallbackList.end());
            }
            for (auto& callback : callbacks)
            {
                if (callback->cancelled.load(std::memory_order_acquire))
                {
                    continue;
                }
                bool handled = false;
                safeInvoke([&]() { handled = callback->function(&event); });
                if (handled)
                {
                    break;
                }
            }
        }
        return processed;
    }

    std::size_t processConditions()
    {
        std::vector<std::shared_ptr<conditional_task>> conditions;
        {
            std::lock_guard lock(conditionalMutex);
            conditions.assign(conditionalQueue.begin(), conditionalQueue.end());
        }

        std::size_t processed = 0;
        for (auto& conditionTask : conditions)
        {
            if (conditionTask->cancelled->load(std::memory_order_acquire))
            {
                removeCondition(conditionTask->id);
                continue;
            }
            if (conditionTask->evaluating.exchange(true, std::memory_order_acquire))
            {
                continue;
            }
            struct EvaluationGuard
            {
                std::atomic_bool& evaluating;

                ~EvaluationGuard()
                {
                    evaluating.store(false, std::memory_order_release);
                }
            } resetEvaluation{conditionTask->evaluating};

            bool ready = false;
            safeInvoke([&]() { ready = conditionTask->predicate(); });
            if (ready && removeCondition(conditionTask->id) &&
                !conditionTask->cancelled->exchange(true, std::memory_order_acq_rel))
            {
                safeInvoke(*conditionTask->function);
                ++processed;
            }
            if (conditionTask->cancelled->load(std::memory_order_acquire))
            {
                removeCondition(conditionTask->id);
            }
        }
        return processed;
    }

    std::size_t processDelays()
    {
        const auto now = clock::now();
        std::size_t limitId;
        {
            std::lock_guard lock(delays->mutex);
            limitId = nextId.load(std::memory_order_relaxed);
        }

        std::size_t processed = 0;
        while (true)
        {
            delayed_task delayed;
            {
                std::lock_guard lock(delays->mutex);
                if (delays->queue.empty() || delays->queue.begin()->second.due > now ||
                    delays->queue.begin()->second.id >= limitId)
                {
                    break;
                }
                delayed = std::move(delays->queue.begin()->second);
                delays->queue.erase(delays->queue.begin());
            }
            if (!delayed.cancelled->load(std::memory_order_relaxed))
            {
                safeInvoke(*delayed.function);
                ++processed;
            }
        }
        return processed;
    }

    template <typename F> void safeInvoke(F&& function)
    {
        try
        {
            function();
        }
        catch (...)
        {
            reportException(std::current_exception());
        }
    }

    void reportException(std::exception_ptr error) noexcept
    {
        try
        {
            std::function<void(std::exception_ptr)> handler;
            {
                std::lock_guard lock(exceptionMutex);
                handler = exceptionHandler;
            }
            if (handler)
            {
                handler(error);
            }
        }
        catch (...)
        {
        }
    }

    bool removeCondition(std::size_t id)
    {
        std::lock_guard lock(conditionalMutex);
        for (auto iterator = conditionalQueue.begin(); iterator != conditionalQueue.end(); ++iterator)
        {
            if ((*iterator)->id == id)
            {
                conditionalQueue.erase(iterator);
                return true;
            }
        }
        return false;
    }

    void removeFrameCallback(std::size_t id)
    {
        std::lock_guard lock(callbackMutex);
        frameCallbackList.remove_if([id](const auto& item) { return item->id == id; });
    }

    void removeEventCallback(std::size_t id)
    {
        std::lock_guard lock(callbackMutex);
        eventCallbackList.remove_if([id](const auto& item) { return item->id == id; });
    }

    clock::time_point lastFrameTime;
    Uint32 callFunctionEvent = invalidUserEvent;
    std::thread::id mainThreadId;
    bool ownsEventsSubsystem = false;
    std::atomic_bool wakePending{false};
    std::atomic_bool quit{false};
    std::atomic_int fps{100};
    std::atomic_size_t nextId{1};

    mutable std::mutex taskMutex;
    std::queue<PostedTask> taskQueue;
    std::size_t nextPostedTaskId = 0;

    std::shared_ptr<delayed_state> delays = std::make_shared<delayed_state>();

    mutable std::mutex conditionalMutex;
    std::list<std::shared_ptr<conditional_task>> conditionalQueue;

    mutable std::mutex callbackMutex;
    std::list<std::shared_ptr<frame_callback>> frameCallbackList;
    std::list<std::shared_ptr<event_callback>> eventCallbackList;

    mutable std::mutex exceptionMutex;
    std::function<void(std::exception_ptr)> exceptionHandler;
};
} // namespace vstd

#endif
