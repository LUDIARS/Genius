// Domain: native-foundation
//@spec SPEC-GENIUS-NATIVE-FUZZ
//fuzz の入口 1 つに、見本 (corpus/<対象>/) のファイルを全部流す。libFuzzer の無いコンパイラでも毎回の ctest で回すため
//  流す前に名前を出すので、落ちたときにどのファイルかが分かる。入口の外へ出た例外はここで受けず、クラッシュと同じく失敗にする
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

int main(int argc, char** argv) {
	std::vector<std::filesystem::path> files;
	for (int i = 1; i < argc; ++i) {
		for (const auto& entry : std::filesystem::directory_iterator(argv[i])) {
			if (entry.is_regular_file()) files.push_back(entry.path());
		}
	}
	if (files.empty()) {
		std::cerr << "no input found; usage: fuzz_corpus <corpus directory>...\n";
		return 2;
	}
	std::ranges::sort(files);
	for (const auto& file : files) {
		std::cout << file.filename().string() << std::endl;
		std::ifstream in(file, std::ios::binary);
		const std::vector<char> bytes{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
		if (!in.is_open() || in.bad()) {
			std::cerr << "cannot read the input\n";
			return 2;
		}
		const std::vector<std::uint8_t> input(bytes.begin(), bytes.end());
		LLVMFuzzerTestOneInput(input.data(), input.size());
	}
	std::cout << files.size() << " input(s)\n";
	return 0;
}
