// Domain: source-readers
//@spec 4. データソースと Tier
#pragma once
//設定された取り込み元ごとにリーダを作る (src/readers/registry.ts)
//  並びは SOURCE_NAMES の順 (Node 版の Map の挿入順と同じ)。値の無い source は飛ばす
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "readers/memoria_reader.hpp"
#include "readers/source_reader.hpp"

namespace gn::readers {

struct ReaderFactoryInputs {
	std::optional<std::string> memory_dir;
	std::optional<std::string> session_logs_dir;
	std::optional<std::string> channel_archives_dir;
	std::optional<std::string> review_dir;
	std::optional<std::string> memoria_base_url;
	std::optional<std::string> claude_projects_dir;
	std::optional<std::string> codex_sessions_dir;
	MemoriaFetch fetch;	//空なら Portus の fetch
};

class ReaderRegistry {
public:
	using Entry = std::pair<std::string, std::unique_ptr<SourceReader>>;

	void add(std::string source, std::unique_ptr<SourceReader> reader);
	//無ければ nullptr
	SourceReader* find(std::string_view source) const;
	const std::vector<Entry>& entries() const { return entries_; }
	std::size_t size() const { return entries_.size(); }

private:
	std::vector<Entry> entries_;
};

//値が有るのに空白だけなら SourceReaderError "source is not configured" (黙って飛ばさない)
ReaderRegistry create_reader_registry(const ReaderFactoryInputs& inputs);
//source の値が無いか空白だけなら SourceReaderError "source is not configured"。知らない source は std::invalid_argument
std::unique_ptr<SourceReader> create_source_reader(std::string_view source, const ReaderFactoryInputs& inputs);
//登録されていなければ SourceReaderError "source is not configured"
SourceReader& require_registered_reader(const ReaderRegistry& registry, std::string_view source);

}
