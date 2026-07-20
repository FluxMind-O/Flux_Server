#ifndef THREAD_H
#define THREAD_H

#include <atomic>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

class ThreadPool {
   private:
    std::vector<std::thread> workers;               //工作线程池
    std::queue<std::function<void()>> tasks;        //任务队列
    std::mutex queue_mutex;                         //保护任务队列
    std::condition_variable condition;              //任务到来时唤醒线程
    std::atomic<bool> stop{false};                 //停止标志

   public:
    explicit ThreadPool(size_t threads);

    template <typename F, typename... Args>  //支持可变参数任务提交
    auto enqueue(F&& f, Args&&... args)
        -> std::future<typename std::result_of<F(Args...)>::type> {
        using return_type = typename std::result_of<F(Args...)>::type;

        //把任务和参数绑在一起，包装成以后可执行的任务对象
        auto task = std::make_shared<std::packaged_task<return_type()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...));

        std::future<return_type> res = task->get_future();
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            if (stop) {
                throw std::runtime_error("Cannot enqueue on stopped ThreadPool");
            }
            tasks.emplace([task]() { (*task)(); });
        }
        condition.notify_one();
        return res;
    }

    ~ThreadPool();
};

#endif
