#pragma once

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

namespace nope::music {

/// Owns the queue, the play order, the cursor and the back history, keeping the
/// playlist bookkeeping out of the engine's threading state. The repeat mode
/// stays on the engine and is passed in: it decides whether an automatic
/// advance repeats the current track and whether the order is shuffled.
class QueueController {
 public:
  /// Replaces the queue and rebuilds the order from `start`.
  void Replace(std::vector<std::string> paths, int repeat_mode);

  void Clear();

  /// Appends at the end of both the queue and the order.
  void Append(const std::vector<std::string>& paths);

  /// Appends at the end of the queue but right after the cursor in the order.
  void InsertNext(const std::vector<std::string>& paths);

  /// Rebuilds the order over the current queue, starting at `start`.
  void Rebuild(std::size_t start, int repeat_mode);

  /// Moves to the next entry. `automatic` is the end-of-track advance, which
  /// repeat-one answers without moving.
  bool StepForward(bool automatic, int repeat_mode);

  /// Moves to the previous entry, or restarts the current one when the history
  /// is empty and repeat-all is off.
  bool StepBack(int repeat_mode);

  /// Re-applies the order for a new repeat mode around the current track.
  void ApplyRepeatMode(int mode);

  bool Empty() const;

  std::size_t Size() const;

  /// Path at a queue index; false when the index is out of range. An empty
  /// path is still a valid entry and is reported as such.
  bool PathAt(int index, std::string* path) const;

  std::vector<std::string> Snapshot() const;

  int CurrentSource() const { return current_.load(); }

 private:
  void BuildOrderLocked(std::size_t start, int repeat_mode);
  void AppendLocked(const std::vector<std::string>& paths, bool after_current);

  mutable std::mutex queue_mutex_;
  mutable std::mutex order_mutex_;
  std::vector<std::string> queue_;
  std::vector<int> order_;
  std::size_t cursor_ = 0;
  std::vector<int> history_;
  std::atomic<int> current_{0};
};

}  // namespace nope::music
