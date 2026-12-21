#pragma once

#include <utility>
#include <vector>

namespace nuka::vr {

// The caller holds the render-cache mutex while changing the queue. Destroy the
// returned references after releasing the mutex, on an allocator-ready game task.
template <class Reference>
class DeferredGeometryReleases {
public:
    bool Retire(Reference& reference)
    {
        if (!reference) return false;
        pending_.push_back(std::move(reference));
        return true;
    }

    bool ClaimTask()
    {
        return !pending_.empty() && !std::exchange(taskQueued_, true);
    }

    std::vector<Reference> Take(bool canRelease)
    {
        std::vector<Reference> ready;
        if (canRelease) {
            ready.swap(pending_);
        }
        return ready;
    }

    bool FinishTask()
    {
        taskQueued_ = false;
        return !pending_.empty();
    }

    bool Empty() const
    {
        return pending_.empty();
    }

    std::size_t Size() const
    {
        return pending_.size();
    }

private:
    std::vector<Reference> pending_;
    bool taskQueued_ = false;
};

}
