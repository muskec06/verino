#include "verino.h"
namespace verino::detail {
AutoBegin* AutoBegin::head_ = nullptr;
bool AutoBegin::begin_all() {
  bool ok = true;
  for (AutoBegin* n = head_; n; n = n->next_) ok = n->fn_(n->obj_) && ok;
  return ok;
}
}  // namespace verino::detail
