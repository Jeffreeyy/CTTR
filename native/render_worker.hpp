#pragma once
#include <functional>
#include <semaphore>
#include <thread>
#include <utility>

namespace cttr::render {
// Single producer, at most one outstanding CPU job. The GS thread owns
// the buffers and waits before reusing them. Idle workers sleep.
class Worker {
    std::binary_semaphore ready{0},done{0};
    std::function<void()> job;
    bool busy=false;
    std::thread thread;
    void run() {
        for (;;) {
            ready.acquire();
            if (!job) return;
            job();
            done.release();
        }
    }
public:
    void wait() {
        if (!busy) return;
        done.acquire();
        busy=false;
        job=nullptr;
    }
    template<class F> void start(F task) {
        wait();
        if (!thread.joinable()) thread=std::thread([this]{run();});
        job=std::move(task);
        busy=true;
        ready.release();
    }
    ~Worker() {
        wait();
        if (thread.joinable()) {
            ready.release();
            thread.join();
        }
    }
};
}
