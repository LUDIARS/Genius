// Domain: source-readers
#pragma once
//source "memoria" のリーダ (src/readers/memoria-reader.ts)
//  loopback の Memoria の HTTP API を GET だけで読む: 日記は月ごとの一覧を全部の月について、
//  notes は Tabula の中継 (/api/tabula/pages) を Tabula が local モードのときだけ、tasks はページ送りで。
//  tasks は詳細の API を叩かず、一覧の項目をそのまま文書にする
//  通信は Portus の fetch (時間切れ・リダイレクト禁止・応答 16 MiB まで)。差し替えはテスト用
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "json/value.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"
#include "readers/source_reader.hpp"

namespace gn::readers {

using MemoriaFetch = net::Fetch;

struct MemoriaReaderOptions {
	//日記を遡る最初の月 (含む)。本番は Unix epoch の月、テストは短くしてよい
	std::optional<std::string> diary_history_start_month;
	clock::Clock now;	//空なら clock::now_ms
	std::optional<std::int64_t> timeout_ms;	//1 回の GET の上限。無ければ 30 秒
	log::WarningSink warning_sink;	//notes を飛ばした理由など。空なら stderr
};

class MemoriaReader : public SourceReader {
public:
	//base_url が loopback の http(s) でなければ config::ConfigError、options が不正なら std::invalid_argument
	explicit MemoriaReader(const std::string& base_url, MemoriaFetch fetch = {}, MemoriaReaderOptions options = {});

	const std::string& source() const override { return source_; }
	int tier() const override { return 1; }
	SourceDocumentBatch list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions& options = {}) override;
	SourceDocument read_document(const SourceDocumentDescriptor& descriptor) override;

private:
	std::vector<SourceDocumentDescriptor> list_diary_descriptors();
	std::vector<SourceDocumentDescriptor> list_note_descriptors();
	std::vector<SourceDocumentDescriptor> list_task_descriptors();
	json::Value get_json(const std::string& endpoint);
	const json::Value& read_cached_payload(const std::string& cache_key, const std::string& locator) const;
	void assert_descriptor(const SourceDocumentDescriptor& descriptor) const;

	std::string source_ = "memoria";
	std::string base_url_;
	std::string diary_history_start_month_;
	MemoriaFetch fetch_;
	clock::Clock now_;
	log::WarningSink warn_;
	int timeout_ms_ = 0;
	//tasks の一覧の項目 ("cache:tasks/<id>" → 項目)。一覧を作り直すたびに捨てる
	std::map<std::string, json::Value> listed_payloads_;
};

}
