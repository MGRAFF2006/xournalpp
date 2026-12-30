/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @license GNU GPLv2 or later
 */

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "control/jobs/Job.h"
#include "control/jobs/Scheduler.h"

namespace {
class TestJob: public Job {
public:
    TestJob(int id, bool onScreen, std::function<void(int)> done): id(id), onScreen(onScreen), done(std::move(done)) {}
    JobType getType() override { return JOB_TYPE_RENDER; }
    bool isOnScreen() const override { return onScreen; }

protected:
    void run() override { done(id); }

private:
    int id;
    bool onScreen;
    std::function<void(int)> done;
};
}  // namespace

TEST(Scheduler, drawsPagesOnScreenBeforeNeighbours) {
    std::vector<int> order;
    std::promise<void> all;
    auto done = [&](int id) {
        order.push_back(id);  // Only the scheduler's thread gets here
        if (order.size() == 6) {
            all.set_value();
        }
    };
    Scheduler scheduler;
    // Page 4 and 5 are on screen. Their neighbours were queued with them, in document order.
    for (int page: {2, 3, 4, 5, 6, 7}) {
        auto* job = new TestJob(page, page == 4 || page == 5, done);
        scheduler.addJob(job, JOB_PRIORITY_URGENT);
        job->unref();
    }
    scheduler.start();
    ASSERT_EQ(all.get_future().wait_for(std::chrono::seconds(10)), std::future_status::ready);
    scheduler.stop();
    EXPECT_EQ(order, (std::vector<int>{4, 5, 2, 3, 6, 7}));
}

TEST(Scheduler, stopsAtAnyMoment) {
    // Hung now and then when stopped just before the thread began to wait for jobs
    for (int i = 0; i < 3000; ++i) {
        Scheduler scheduler;
        scheduler.start();
        for (int spin = 0; spin < i % 100 * 50; ++spin) {
            std::atomic_signal_fence(std::memory_order_seq_cst);
        }
        scheduler.stop();
    }
}
