#include "verino.h"
namespace verino::detail {
AutoBegin* AutoBegin::head_ = nullptr;
bool AutoBegin::started_ = false;
// An object at file scope waits in the list: the chip is not set up yet. One that is made later, inside the app, begins at once and leaves no trace in the
// list, since it may be gone again soon.
AutoBegin::AutoBegin(bool (*fn)(void*), void* obj) : fn_(fn), obj_(obj), next_(nullptr) {
  if (!started_) {
    next_ = head_;
    head_ = this;
  } else if (!fn(obj)) {
    log::error("begin failed");   // not fatal as at the start: the app may ask with begin() and go another way
  }
}
bool AutoBegin::begin_all() {
  bool ok = true;
  started_ = true;
  for (AutoBegin* n = head_; n; n = n->next_) ok = n->fn_(n->obj_) && ok;
  return ok;
}
}  // namespace verino::detail
