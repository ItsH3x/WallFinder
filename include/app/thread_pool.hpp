#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>

namespace wallpaper {

enum class TaskPriority : int {
    Low = 0,
    Normal = 1,
    High = 2
};

class ThreadPool {
public:
    explicit ThreadPool(size_t threads = 0) : stop_(false) {
        if (threads == 0) {
            threads = std::thread::hardware_concurrency();
            if (threads == 0) {
                threads = 4;
            }
        }

        workers_.reserve(threads);
        for (size_t i = 0; i < threads; ++i) {
            workers_.emplace_back([this]() {
                while (true) {
                    std::function<void()> task;
                    {
                        std::unique_lock<std::mutex> lock(this->queue_mutex_);
                        this->cv_.wait(lock, [this]() {
                            return this->stop_.load(std::memory_order_relaxed) || !this->tasks_.empty();
                        });

                        if (this->stop_.load(std::memory_order_relaxed) && this->tasks_.empty()) {
                            return;
                        }

                        task = std::move(const_cast<ScheduledTask&>(this->tasks_.top()).fn);
                        this->tasks_.pop();
                    }

                    task();
                }
            });
        }
    }

    ~ThreadPool() {
        shutdown();
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    template <typename F, typename... Args>
    auto enqueue(F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>> {
        return enqueue_priority(TaskPriority::Normal, false, std::forward<F>(f), std::forward<Args>(args)...);
    }

    template <typename F, typename... Args>
    auto enqueue_priority(TaskPriority priority, bool lifo, F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>> {
        using return_type = std::invoke_result_t<F, Args...>;

        auto task = std::make_shared<std::packaged_task<return_type()>>(
            [func = std::forward<F>(f), ...fargs = std::forward<Args>(args)]() mutable {
                return std::invoke(std::forward<decltype(func)>(func), std::forward<decltype(fargs)>(fargs)...);
            }
        );

        std::future<return_type> res = task->get_future();
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            if (stop_.load(std::memory_order_relaxed)) {
                throw std::runtime_error("Cannot enqueue on stopped ThreadPool");
            }
            uint64_t seq = ++next_seq_;
            tasks_.push(ScheduledTask{
                static_cast<int>(priority),
                lifo,
                seq,
                [task]() { (*task)(); }
            });
        }
        cv_.notify_one();
        return res;
    }

    void request_stop(bool drop_pending = false) {
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            stop_.store(true, std::memory_order_release);
            if (drop_pending) {
                while (!tasks_.empty()) {
                    tasks_.pop();
                }
            }
        }
        cv_.notify_all();
    }

    void shutdown(bool drop_pending = false) {
        request_stop(drop_pending);

        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
    }

    size_t size() const noexcept {
        return workers_.size();
    }

    size_t pending_tasks() const {
        std::unique_lock<std::mutex> lock(queue_mutex_);
        return tasks_.size();
    }

    bool is_stopped() const noexcept {
        return stop_.load(std::memory_order_relaxed);
    }

private:
    struct ScheduledTask {
        int priority{1};
        bool lifo{false};
        uint64_t seq{0};
        std::function<void()> fn;

        bool operator<(const ScheduledTask& other) const noexcept {
            if (priority != other.priority) {
                return priority < other.priority; // Mayor prioridad sale primero
            }
            if (lifo && other.lifo) {
                return seq < other.seq; // LIFO: tarea más reciente (mayor seq) sale primero
            }
            return seq > other.seq; // FIFO por defecto: menor seq sale primero
        }
    };

    std::vector<std::thread> workers_;
    std::priority_queue<ScheduledTask> tasks_;
    uint64_t next_seq_{0};
    mutable std::mutex queue_mutex_;
    std::condition_variable cv_;
    std::atomic<bool> stop_;
};

} // namespace wallpaper
