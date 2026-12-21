#include "DeferredGeometryReleases.h"

#include <atomic>
#include <iostream>
#include <memory>
#include <thread>
#include <unordered_map>

namespace {

thread_local bool havokReady = false;

struct Geometry {
    std::atomic_uint& released;
    std::atomic_uint& unsafeReleases;

    ~Geometry()
    {
        ++released;
        if (!havokReady) ++unsafeReleases;
    }
};

using GeometryReference = std::unique_ptr<Geometry>;

}

int main()
{
    std::atomic_uint released{0};
    std::atomic_uint unsafeReleases{0};
    const auto makeGeometry = [&] { return std::make_unique<Geometry>(released, unsafeReleases); };

    // Negative control for the reported path: deleting a final reference as
    // part of worker-thread cache removal runs teardown on that worker.
    std::thread baseline([&] {
        std::unordered_map<int, GeometryReference> records;
        records[0] = makeGeometry();
        records.erase(0);
    });
    baseline.join();
    if (released != 1 || unsafeReleases != 1) return 1;

    nuka::vr::DeferredGeometryReleases<GeometryReference> queue;
    bool singleTask = false;
    std::thread prepare([&] {
        std::unordered_map<int, GeometryReference> records;
        records[0] = makeGeometry();
        records[1] = makeGeometry();
        queue.Retire(records.at(0));
        records.erase(0);
        queue.Retire(records.at(1));
        records[1] = makeGeometry();
        queue.Retire(records.at(1));
        records.erase(1);
        singleTask = queue.ClaimTask() && !queue.ClaimTask();
    });
    prepare.join();
    if (!singleTask || released != 1 || unsafeReleases != 1) return 2;

    // An unsuitable task leaves every reference queued. The same applies
    // when a cached draw is still using a geometry from this batch.
    if (!queue.Take(false).empty() || queue.ClaimTask() || !queue.FinishTask()) return 3;
    if (!queue.ClaimTask() || !queue.Take(false).empty() || !queue.FinishTask()) return 4;

    havokReady = true;
    if (!queue.ClaimTask()) return 5;
    auto ready = queue.Take(true);
    if (ready.size() != 3 || released != 1 || queue.ClaimTask()) return 6;

    // A new eviction while a batch is being released is kept for the next task.
    auto next = makeGeometry();
    queue.Retire(next);
    if (next || queue.ClaimTask()) return 7;
    ready.clear();
    if (released != 4 || unsafeReleases != 1 || !queue.FinishTask()) return 8;
    if (!queue.ClaimTask()) return 9;
    queue.Take(true).clear();
    if (released != 5 || unsafeReleases != 1 || queue.FinishTask() || queue.ClaimTask()) return 10;

    std::cout << "PASS: worker eviction, replacement, deferred batch, allocator gate and retry\n";
}
