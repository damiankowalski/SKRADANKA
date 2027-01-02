#include "pnpch.h"
#include "Penumbra/Net/MatchCode.h"

#include "Penumbra/Core/CommandLine.h"

#include <cstdlib>
#include <random>

namespace Penumbra {

	bool ReadMatchCode(const CommandLine& args, std::string& code, std::string& error)
	{
		code.clear();
		if (const std::optional<std::string> given = args.GetValue("code"))
			code = *given;
		else if (const std::optional<std::string> file = args.GetValue("code-file"))
		{
			std::ifstream stream(*file);
			if (!stream || !std::getline(stream, code))
			{
				error = std::format("--code-file: cannot read a code from '{}'", *file);
				return false;
			}
			while (!code.empty() && (code.back() == '\r' || code.back() == ' '))
				code.pop_back();
		}
		else if (const char* variable = std::getenv(MatchCodeVariable); variable && *variable)
			code = variable;
		else if (args.HasFlag("code") || args.HasFlag("code-file"))
		{
			error = "--code and --code-file need something after them";
			return false;
		}
		else
			return true;

		const bool printable = std::all_of(code.begin(), code.end(), [](char c) { return c > ' ' && c <= '~'; });
		if (printable && code.size() >= MatchCodeShortest && code.size() <= MatchCodeLongest)
			return true;
		code.clear();
		error = std::format("The match code has to be {} to {} letters, digits and signs, without spaces", MatchCodeShortest, MatchCodeLongest);
		return false;
	}

	bool CheckListenAddress(const std::string& bindAddress, const std::string& code, std::string& error)
	{
		if (!code.empty() || bindAddress.starts_with("127."))
			return true;
		error = std::format("Listening on {} lets other machines in: that needs a match code (--code, --code-file or {})", bindAddress, MatchCodeVariable);
		return false;
	}

	std::string MakeNetToken()
	{
		std::random_device source;
		std::string token;
		while (token.size() < 16)
		{
			const uint32_t part = source();
			for (int i = 0; i < 4; i++)
				token += static_cast<char>((part >> (8 * i)) & 0xFF);
		}
		return token;
	}

}
