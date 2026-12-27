#pragma once
#include "SteamPort.h"

#include <memory>

namespace Steam
{

// Steam itself. There can be one in a program.
std::unique_ptr<SteamPort> MakeSteamSdk();

} // namespace Steam
