#include "RigHistory.h"

namespace clipper::native {

void RigHistory::record(RigSnapshot before, RigSnapshot after) {
    if (before == after) return;
    redo_.clear();
    undo_.push_back({std::move(before), std::move(after)});
    while (undo_.size() > capacity_) undo_.pop_front();
}

std::optional<RigHistory::Step> RigHistory::undo() {
    if (undo_.empty()) return std::nullopt;
    Entry e = std::move(undo_.back());
    undo_.pop_back();
    Step step{e.after, e.before};
    redo_.push_back(std::move(e));
    return step;
}

std::optional<RigHistory::Step> RigHistory::redo() {
    if (redo_.empty()) return std::nullopt;
    Entry e = std::move(redo_.back());
    redo_.pop_back();
    Step step{e.before, e.after};
    undo_.push_back(std::move(e));
    return step;
}

}  // namespace clipper::native
