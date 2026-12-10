#pragma once
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

/// Background workers for slow things (downloads, decoding). Jobs return a
/// callback that runs on the UI thread in RunCompleted(), so UI state and GPU
/// textures are only ever touched there.
/// Workers start when there is work and end after 30 s without any, so an idle app
/// (e.g. running in the background) has none. They are detached on destruction:
/// closing the app never waits on a stalled download (the process exit ends them).
class JobPool {
public:
    using Done = std::function<void()>;          // runs on the UI thread
    using Job = std::function<Done()>;           // runs on a worker

    explicit JobPool(int threads = 6) : m_s(std::make_shared<State>()) { m_s->max = threads; }

    ~JobPool()
    {
        std::lock_guard<std::mutex> lock(m_s->m);
        m_s->stop = true;
        m_s->queue.clear();
        m_s->cv.notify_all();
    }

    JobPool(const JobPool&) = delete;
    JobPool& operator=(const JobPool&) = delete;

    void Submit(Job job)
    {
        std::lock_guard<std::mutex> lock(m_s->m);
        m_s->queue.push_back(std::move(job));
        // another worker if every one is busy (up to the limit)
        if (m_s->alive - m_s->running < (int)m_s->queue.size() && m_s->alive < m_s->max) {
            ++m_s->alive;
            std::thread(Worker, m_s).detach();
        }
        m_s->cv.notify_one();
    }

    /// Call once per frame on the UI thread.
    void RunCompleted()
    {
        std::vector<Done> done;
        {
            std::lock_guard<std::mutex> lock(m_s->m);
            done.swap(m_s->completed);
        }
        for (auto& d : done) d();
    }

    bool Busy() const
    {
        std::lock_guard<std::mutex> lock(m_s->m);
        return !m_s->queue.empty() || m_s->running > 0 || !m_s->completed.empty();
    }

private:
    struct State {
        mutable std::mutex m;
        std::condition_variable cv;
        std::deque<Job> queue;
        std::vector<Done> completed;
        int running = 0;
        int alive = 0; // workers that exist
        int max = 6;
        bool stop = false;
    };

    static void Worker(std::shared_ptr<State> s)
    {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(s->m);
                const bool work = s->cv.wait_for(lock, std::chrono::seconds(30), [&] { return s->stop || !s->queue.empty(); });
                if (s->stop || !work) { --s->alive; return; } // closing, or idle for a while
                job = std::move(s->queue.front());
                s->queue.pop_front();
                ++s->running;
            }
            Done done = job();
            std::lock_guard<std::mutex> lock(s->m);
            --s->running;
            if (done) s->completed.push_back(std::move(done));
        }
    }
    std::shared_ptr<State> m_s;
};
