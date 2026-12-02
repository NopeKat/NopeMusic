#include <string>
#include <vector>

#include "playback/queue_controller.h"
#include "test_support.h"

namespace nope::music {
namespace {

NOPE_TEST(QueueReplaceSetsCurrentAndExposesPaths) {
  QueueController controller;
  controller.Replace({"a", "b", "c"}, 0);
  std::string path = "unchanged";

  NOPE_CHECK_EQ(3u, controller.Size());
  NOPE_CHECK_EQ(0, controller.CurrentSource());
  NOPE_CHECK(controller.PathAt(1, &path));
  NOPE_CHECK_EQ(std::string("b"), path);
  NOPE_CHECK(!controller.PathAt(3, &path));
}

NOPE_TEST(QueueStepForwardStopsAtTheEndUnlessRepeatingAll) {
  QueueController controller;
  controller.Replace({"a", "b"}, 0);
  NOPE_CHECK(controller.StepForward(false, 0));
  NOPE_CHECK_EQ(1, controller.CurrentSource());
  NOPE_CHECK(!controller.StepForward(false, 0));

  NOPE_CHECK(controller.StepForward(false, 2));
  NOPE_CHECK_EQ(0, controller.CurrentSource());
}

NOPE_TEST(QueueRepeatOneHoldsTheCursorOnAutomaticAdvance) {
  QueueController controller;
  controller.Replace({"a", "b"}, 0);
  NOPE_CHECK(controller.StepForward(true, 1));
  NOPE_CHECK_EQ(0, controller.CurrentSource());
}

NOPE_TEST(QueueStepBackWalksTheHistory) {
  QueueController controller;
  controller.Replace({"a", "b"}, 0);
  controller.StepForward(false, 0);
  NOPE_CHECK(controller.StepBack(0));
  NOPE_CHECK_EQ(0, controller.CurrentSource());
}

NOPE_TEST(QueueAppendKeepsTheCursorAndInsertsAtTheEnd) {
  QueueController controller;
  controller.Replace({"a", "b"}, 0);
  controller.StepForward(false, 0);
  controller.Append({"c"});

  NOPE_CHECK_EQ(1, controller.CurrentSource());
  NOPE_CHECK_EQ(3u, controller.Size());
  NOPE_CHECK(controller.StepForward(false, 0));
  NOPE_CHECK_EQ(2, controller.CurrentSource());
}

NOPE_TEST(QueueInsertNextPlaysBeforeTheRest) {
  QueueController controller;
  controller.Replace({"a", "b"}, 0);
  controller.InsertNext({"x"});

  NOPE_CHECK(controller.StepForward(false, 0));
  std::string path;
  NOPE_CHECK(controller.PathAt(controller.CurrentSource(), &path));
  NOPE_CHECK_EQ(std::string("x"), path);
}

NOPE_TEST(QueueClearDropsOrderAndHistory) {
  QueueController controller;
  controller.Replace({"a", "b"}, 0);
  controller.StepForward(false, 0);
  controller.Clear();

  NOPE_CHECK(controller.Empty());
  NOPE_CHECK_EQ(0, controller.CurrentSource());
  NOPE_CHECK(!controller.StepBack(0));
}

NOPE_TEST(QueueRepeatModeKeepsTheAnchorFirst) {
  QueueController controller;
  controller.Replace({"a", "b", "c"}, 0);
  controller.StepForward(false, 0);
  controller.ApplyRepeatMode(3);

  NOPE_CHECK_EQ(1, controller.CurrentSource());
  std::string path;
  NOPE_CHECK(controller.PathAt(controller.CurrentSource(), &path));
  NOPE_CHECK_EQ(std::string("b"), path);
  NOPE_CHECK(controller.StepForward(false, 3));
}

NOPE_TEST(QueuePathAtAcceptsAnEmptyEntry) {
  QueueController controller;
  controller.Replace({"", "b"}, 0);
  std::string path = "unchanged";

  NOPE_CHECK(controller.PathAt(0, &path));
  NOPE_CHECK(path.empty());
}

}  // namespace
}  // namespace nope::music

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "queue_controller");
}
