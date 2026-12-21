#pragma once

#include "srvp/interface.hpp"

namespace srvp {

// SRVP_VERIFY: wraps "ours" so that every call is also run (on copies of its outputs) by "reference", an
// original pipeline, and differences or writes past the end are logged. Diagnostics only.
SrVP* createVerifier(SrVP* ours, SrVP* reference);
void verifyReport();

}  // namespace srvp
