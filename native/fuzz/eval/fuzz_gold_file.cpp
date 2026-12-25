// Domain: cli-and-eval
//@spec SPEC-GENIUS-NATIVE-FUZZ
//検索の評価の正解データのファイル (JSONL)
#include "eval/gold_records.hpp"
#include "fuzz_support.hpp"
#include "temp_dir.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	static const test::TempDir directory;
	const std::string path = directory.file("gold.jsonl");
	fuzz::write_file(path, fuzz::bytes_of(data, size));
	fuzz::refuses<eval::GoldRecordError>([&] {
		const auto records = eval::load_gold_records(path);
		fuzz::require(records && !records->empty(), "a file that is read has records");
		for (const auto& record : *records) fuzz::require(!record.query.empty() && !record.expected_source_refs.empty(), "a record has a query and references");
	});
	return 0;
}
