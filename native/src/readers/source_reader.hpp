// Domain: source-readers
#pragma once
//取り込み元 (source) を読むリーダの共通の型 (src/readers/source-reader.ts)
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "json/value.hpp"

namespace gn::readers {

inline constexpr std::array<std::string_view, 7> SOURCE_NAMES = {
	"memory", "session-logs", "channel-archives", "review", "memoria", "claude-jsonl", "codex-jsonl",
};

bool is_source_name(std::string_view value);

//mtimeMs は Node の fs.Stats.mtimeMs と同じ double (小数の ms を持つ)。DB の cursor を Node 版と共有するため
struct CursorPosition {
	double mtime_ms = 0;
	std::string locator;

	bool operator==(const CursorPosition&) const = default;
};

struct CatchUp {
	CursorPosition target;
	CursorPosition before;

	bool operator==(const CatchUp&) const = default;
};

//上の位置が確定済みの最新の高水位。Tier 2 は古い backlog の消化と、高水位より後に来たものの追いつきを足す
struct ReaderCursor : CursorPosition {
	std::optional<CursorPosition> backfill;
	std::optional<CatchUp> catch_up;

	bool operator==(const ReaderCursor&) const = default;
};

struct SourceDocumentDescriptor {
	std::string source;
	int tier = 1;
	std::string locator;	//source から見た安定したパスか API の resource key
	double mtime_ms = 0;
	std::optional<double> size_bytes;
	std::optional<std::string> native_id;	//リーダだけが使う安定 id (API のパス・Review の manifest のパス)

	bool operator==(const SourceDocumentDescriptor&) const = default;
};

//Tier 2 の transcript は全文を持たず、読むたびに頭から流す (何度でも最初から流せる)
class ContentStream {
public:
	virtual ~ContentStream() = default;
	//次の断片。終わりなら std::nullopt
	virtual std::optional<std::string> next() = 0;
};
using ContentStreamFactory = std::function<std::unique_ptr<ContentStream>()>;

using SourceDocumentContent = std::variant<std::string, ContentStreamFactory>;

struct SourceDocument {
	SourceDocumentDescriptor descriptor;
	std::string source_ref;
	std::optional<std::string> title;
	SourceDocumentContent content;
	json::Value metadata = json::Value::object();
};

struct ListDocumentsOptions {
	//Tier 2 の 1 回の読み込み本数の上限。無ければ未読を全部。Tier 1 は見ない
	std::optional<double> budget_files;
};

struct SourceDocumentBatch {
	std::vector<SourceDocumentDescriptor> documents;
	//バッチを全部歩いた後でだけ保存する。失敗した文書は ingest_failures に隔離されるので先へ進めてよい
	std::optional<ReaderCursor> next_cursor;
};

class SourceReader {
public:
	virtual ~SourceReader() = default;
	virtual const std::string& source() const = 0;
	virtual int tier() const = 0;
	virtual SourceDocumentBatch list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions& options = {}) = 0;
	virtual SourceDocument read_document(const SourceDocumentDescriptor& descriptor) = 0;
};

std::string source_ref_for(const SourceDocumentDescriptor& descriptor);

}
