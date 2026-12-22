#pragma once

#include "forwarding.hpp"

namespace srvp {

// The modern pipeline: SSE2 versions of the slots it implements, everything else forwarded to an
// original pipeline (see README.md). isNative(slot) says which is which.
SrVP* createModern(SrVP* inner);
bool isNative(int slot);

}  // namespace srvp
