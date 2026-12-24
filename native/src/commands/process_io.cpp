// Domain: cli-and-eval
//@spec 4.5 Windows
#include "commands/process_io.hpp"

#include "text/utf8_decode.hpp"

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#endif

namespace gn::commands {

#ifdef _WIN32
namespace {

std::string to_utf8(const wchar_t* text) {
	const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1) return {};
	std::string out(static_cast<std::size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
	out.pop_back();	//終端の NUL
	return out;
}

}

std::vector<std::string> utf8_arguments(int argc, char** argv) {
	int count = 0;
	wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
	std::vector<std::string> out;
	if (wide == nullptr) {
		for (int i = 1; i < argc; ++i) out.push_back(text::decode_utf8_lossy(argv[i]));
		return out;
	}
	for (int i = 1; i < count; ++i) out.push_back(to_utf8(wide[i]));
	LocalFree(wide);
	return out;
}

Utf8Console::Utf8Console() : previous_(GetConsoleOutputCP()) {
	if (previous_ != 0) SetConsoleOutputCP(CP_UTF8);
}
Utf8Console::~Utf8Console() {
	if (previous_ != 0) SetConsoleOutputCP(previous_);
}

#else

std::vector<std::string> utf8_arguments(int argc, char** argv) {
	std::vector<std::string> out;
	for (int i = 1; i < argc; ++i) out.push_back(text::decode_utf8_lossy(argv[i]));
	return out;
}

Utf8Console::Utf8Console() = default;
Utf8Console::~Utf8Console() = default;

#endif

}
