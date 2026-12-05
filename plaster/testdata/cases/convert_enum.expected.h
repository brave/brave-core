#include "base/check.h"

class BraveCommand;

enum class Command {
  kOpen = 0,
  kClose = 1,
  kBraveShare = 2,
  kBraveCopy = 3,
  kBravePaste = 4,
  kMaxValue = kBravePaste,
};

enum Type {
  LIST,
  TREE_NODE,
};
