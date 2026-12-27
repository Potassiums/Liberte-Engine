#pragma once
// Which ways to other computers there are. Plugins add to them.
#include "Engine/Network/Transport.h"

#include <functional>
#include <memory>

namespace Engine
{

struct TransportKind
{
	std::string Name;  // What its addresses begin with, before the colon: "steam".
	std::string Owner; // The id of a plugin, or empty for the engine's own.
	std::string Note;
	// `port` is for addresses that could name one and do not.
	std::function<Result<std::unique_ptr<Transport>>(uint16_t port)> Open;
};

// What needs no plugin: "memory" and "udp".
std::vector<TransportKind> MakeEngineTransports();

// One for this address, which does not listen or connect yet. It says which kinds there are if there is none.
Result<std::unique_ptr<Transport>> OpenTransport(
	const std::vector<TransportKind>& kinds, const std::string& address, uint16_t port);

} // namespace Engine
