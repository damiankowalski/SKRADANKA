#pragma once

#include "Penumbra/Core/Base.h"

#include <string>

namespace Penumbra {

	class CommandLine;

	// The code of a match: both players and the server are started with the same one (docs/Multiplayer.md, "On the internet").
	constexpr size_t MatchCodeShortest = 8, MatchCodeLongest = 64;
	constexpr const char* MatchCodeVariable = "PENUMBRA_MATCH_CODE";
	constexpr const char* MatchCodeValue = "match_code"; // the scripts' game value

	// From --code <text>, --code-file <file> or the environment variable, in this order; empty when none is given. False with a
	// message when it cannot be one. No message says what was given.
	bool ReadMatchCode(const CommandLine& args, std::string& code, std::string& error);

	// May a server with this code listen there? Without one only on this machine.
	bool CheckListenAddress(const std::string& bindAddress, const std::string& code, std::string& error);

	// 16 bytes nobody can guess, from the system's own source and not from the scene's seed.
	std::string MakeNetToken();

}
