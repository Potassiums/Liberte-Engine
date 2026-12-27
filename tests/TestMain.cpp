#define DOCTEST_CONFIG_IMPLEMENT
#include "Engine/Audio/AudioDevice.h"
#include "Engine/Core/Failures.h"
#include "Engine/Network/UdpSocket.h"

#include <doctest/doctest.h>

#include <cstdlib>

int main(int argc, char** argv)
{
	Engine::SendFailuresToStderr();
	// Whatever a test does, and whatever a program does that it starts, nobody hears it, and no other computer does.
	for (const char* variable : {Engine::AudioDevice::s_SilenceVariable, Engine::s_OnlyHereVariable})
	{
#ifdef _WIN32
		_putenv_s(variable, "1");
#else
		setenv(variable, "1", 1);
#endif
	}
	doctest::Context context(argc, argv);
	return context.run();
}
