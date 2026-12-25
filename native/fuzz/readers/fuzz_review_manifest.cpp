// Domain: source-readers
//@spec SPEC-GENIUS-NATIVE-FUZZ
//review の latest.json (日付の指すディレクトリの Markdown を読むところまで)
#include <filesystem>

#include "fuzz_support.hpp"
#include "readers/reader_error.hpp"
#include "readers/review_reader.hpp"
#include "temp_dir.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	static const test::TempDir directory;
	std::filesystem::create_directories(directory.path() / "project" / "2026-01-01");
	fuzz::write_file(directory.file("project/2026-01-01/review.md"), "# Review\n\nbody\n");
	fuzz::write_file(directory.file("project/latest.json"), fuzz::bytes_of(data, size));

	readers::ReviewReader reader(directory.path().string());
	fuzz::refuses<readers::SourceReaderError>([&] {
		for (const auto& descriptor : reader.list_documents(std::nullopt).documents) {
			const auto document = reader.read_document(descriptor);
			fuzz::require(document.title == "Review", "the review is read");
		}
	});
	return 0;
}
