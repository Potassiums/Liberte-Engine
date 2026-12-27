#include "Engine/Network/TransportKinds.h"

#include "Engine/Core/Text.h"
#include "Engine/Network/MemoryTransport.h"
#include "Engine/Network/UdpTransport.h"

#include <algorithm>
#include <format>

namespace Engine
{

std::vector<TransportKind> MakeEngineTransports()
{
	std::vector<TransportKind> kinds;
	kinds.push_back({.Name = "memory",
		.Note = "Between games in this program. After the colon comes any name",
		.Open = [network = std::make_shared<MemoryNetwork>()](uint16_t)
		{ return Result(std::unique_ptr<Transport>(std::make_unique<MemoryTransport>(network))); }});
	// Nothing of the system is asked before somebody wants it.
	kinds.push_back({.Name = "udp",
		.Note =
			"Straight to another computer, best in the local network: 'udp:' to host, 'udp:192.168.0.5:7777' to join. "
			"Not encrypted",
		.Open = [network = std::make_shared<std::weak_ptr<UdpNetwork>>()](
					uint16_t port) -> Result<std::unique_ptr<Transport>>
		{
			std::shared_ptr<UdpNetwork> open = network->lock();
			if (!open)
			{
				Result<std::shared_ptr<UdpNetwork>> made = OpenUdp();
				if (!made)
					return made.GetError();
				*network = open = made.Take();
			}
			return std::unique_ptr<Transport>(std::make_unique<UdpTransport>(std::move(open), port));
		}});
	return kinds;
}

Result<std::unique_ptr<Transport>> OpenTransport(
	const std::vector<TransportKind>& kinds, const std::string& address, uint16_t port)
{
	const size_t colon = address.find(':');
	const auto found =
		std::ranges::find(kinds, colon == std::string::npos ? "" : address.substr(0, colon), &TransportKind::Name);
	if (found != kinds.end())
		return found->Open(port);
	std::vector<std::string> names;
	for (const TransportKind& kind : kinds)
		names.push_back("'" + kind.Name + ":'");
	return Error{std::format("nothing here can reach '{}'. {}", address,
		names.empty() ? "There is no way to other computers at all: a plugin can bring one"
					  : "An address begins with " + JoinWords(names, "or"))};
}

} // namespace Engine
