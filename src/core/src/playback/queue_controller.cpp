#include "playback/queue_controller.h"

#include <algorithm>
#include <random>
#include <utility>

namespace nope::music {

namespace {

constexpr int kRepeatOne = 1;
constexpr int kRepeatAll = 2;
constexpr int kRepeatShuffle = 3;

// One generator per thread: the order only needs to be surprising, not
// reproducible, and a shared engine would need another lock.
std::mt19937& ShuffleEngine() {
  thread_local std::mt19937 engine{std::random_device{}()};
  return engine;
}

}  // namespace

void QueueController::Replace(std::vector<std::string> paths, int repeat_mode) {
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    queue_ = std::move(paths);
  }
  Rebuild(0, repeat_mode);
}

void QueueController::Clear() {
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    queue_.clear();
  }
  {
    std::lock_guard<std::mutex> lock(order_mutex_);
    order_.clear();
    cursor_ = 0;
    history_.clear();
  }
  current_.store(0);
}

void QueueController::Append(const std::vector<std::string>& paths) {
  AppendLocked(paths, false);
}

void QueueController::InsertNext(const std::vector<std::string>& paths) {
  AppendLocked(paths, true);
}

void QueueController::AppendLocked(const std::vector<std::string>& paths,
                                   bool after_current) {
  std::vector<int> added;
  added.reserve(paths.size());
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    for (const std::string& path : paths) {
      queue_.push_back(path);
      added.push_back(static_cast<int>(queue_.size()) - 1);
    }
  }

  std::lock_guard<std::mutex> lock(order_mutex_);
  if (order_.empty()) {
    order_ = added;
    cursor_ = 0;
    history_.clear();
    current_.store(added.front());
    return;
  }
  if (!after_current) {
    order_.insert(order_.end(), added.begin(), added.end());
    return;
  }
  if (cursor_ >= order_.size()) {
    cursor_ = order_.size() - 1;
  }
  order_.insert(order_.begin() + static_cast<std::ptrdiff_t>(cursor_ + 1),
                added.begin(), added.end());
}

void QueueController::Rebuild(std::size_t start, int repeat_mode) {
  std::lock_guard<std::mutex> queue_lock(queue_mutex_);
  std::lock_guard<std::mutex> order_lock(order_mutex_);
  BuildOrderLocked(start, repeat_mode);
}

void QueueController::BuildOrderLocked(std::size_t start, int repeat_mode) {
  order_.clear();
  for (int i = 0; i < static_cast<int>(queue_.size()); ++i) {
    order_.push_back(i);
  }
  if (order_.empty()) {
    cursor_ = 0;
    current_.store(0);
    history_.clear();
    return;
  }
  if (start >= order_.size()) {
    start = 0;
  }
  const int anchor = order_[start];
  if (repeat_mode == kRepeatShuffle) {
    std::vector<int> rest;
    for (int value : order_) {
      if (value != anchor) {
        rest.push_back(value);
      }
    }
    std::shuffle(rest.begin(), rest.end(), ShuffleEngine());
    order_.clear();
    order_.push_back(anchor);
    order_.insert(order_.end(), rest.begin(), rest.end());
  }
  cursor_ = 0;
  current_.store(anchor);
  history_.clear();
}

bool QueueController::StepForward(bool automatic, int repeat_mode) {
  std::lock_guard<std::mutex> lock(order_mutex_);
  if (order_.empty()) {
    return false;
  }
  if (automatic && repeat_mode == kRepeatOne) {
    return true;
  }
  history_.push_back(order_[cursor_]);
  if (cursor_ + 1 < order_.size()) {
    ++cursor_;
  } else if (repeat_mode == kRepeatAll) {
    cursor_ = 0;
  } else {
    return false;
  }
  current_.store(order_[cursor_]);
  return true;
}

bool QueueController::StepBack(int repeat_mode) {
  std::lock_guard<std::mutex> lock(order_mutex_);
  if (order_.empty()) {
    return false;
  }
  if (!history_.empty()) {
    const int previous = history_.back();
    history_.pop_back();
    const auto it = std::find(order_.begin(), order_.end(), previous);
    if (it != order_.end()) {
      cursor_ = static_cast<std::size_t>(it - order_.begin());
    }
  } else if (repeat_mode == kRepeatAll) {
    cursor_ = order_.size() - 1;
  } else {
    // Restart the current track.
    return true;
  }
  current_.store(order_[cursor_]);
  return true;
}

void QueueController::ApplyRepeatMode(int mode) {
  std::lock_guard<std::mutex> queue_lock(queue_mutex_);
  std::lock_guard<std::mutex> order_lock(order_mutex_);
  if (order_.empty()) {
    return;
  }
  const int anchor = order_[cursor_];
  std::vector<int> rebuilt;
  rebuilt.reserve(queue_.size());
  for (int i = 0; i < static_cast<int>(queue_.size()); ++i) {
    rebuilt.push_back(i);
  }
  if (mode == kRepeatShuffle) {
    std::vector<int> rest;
    for (int value : rebuilt) {
      if (value != anchor) {
        rest.push_back(value);
      }
    }
    std::shuffle(rest.begin(), rest.end(), ShuffleEngine());
    rebuilt.clear();
    rebuilt.push_back(anchor);
    rebuilt.insert(rebuilt.end(), rest.begin(), rest.end());
    cursor_ = 0;
  } else {
    cursor_ = static_cast<std::size_t>(anchor);
  }
  order_ = std::move(rebuilt);
  current_.store(anchor);
  history_.clear();
}

bool QueueController::Empty() const {
  std::lock_guard<std::mutex> lock(queue_mutex_);
  return queue_.empty();
}

std::size_t QueueController::Size() const {
  std::lock_guard<std::mutex> lock(queue_mutex_);
  return queue_.size();
}

bool QueueController::PathAt(int index, std::string* path) const {
  std::lock_guard<std::mutex> lock(queue_mutex_);
  if (path == nullptr || index < 0 ||
      index >= static_cast<int>(queue_.size())) {
    return false;
  }
  *path = queue_[static_cast<std::size_t>(index)];
  return true;
}

std::vector<std::string> QueueController::Snapshot() const {
  std::lock_guard<std::mutex> lock(queue_mutex_);
  return queue_;
}

}  // namespace nope::music
