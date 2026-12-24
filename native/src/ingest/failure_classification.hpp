// Domain: ingest-pipeline
#pragma once
//ingest 中の例外を bounded な分類へ落とす (src/ingest/failure-classification.ts)
//  SourceReaderError / EmbeddingError / DistillationBackendError / DistillationOutputError は自前のコードが組み立てる管理された
//  文面なので、絶対パスを basename に落として切り詰めて使う。未知の例外は文書の本文・LLM の出力の断片を含み得るので what() を
//  転記しない (spec/feature/operations.md §4)。かわりに型の名前・error_code・入れ子の例外 (std::nested_exception) の型の名前を残す
//  (「Error」だけでは診断できない、Memoria #694)。C++ の例外はスタックを持たないので、TS 版の「スタックの先頭のフレーム」は無い
#include <exception>
#include <string>
#include <string_view>

namespace gn::ingest {

//ingest_failures.error_kind の統制語彙 (IngestErrorKind)
inline constexpr std::string_view SOURCE_READ_FAILED = "source-read-failed";
inline constexpr std::string_view EMBEDDING_FAILED = "embedding-failed";
inline constexpr std::string_view DISTILLATION_OUTPUT_INVALID = "distillation-output-invalid";
inline constexpr std::string_view PROCESSING_FAILED = "processing-failed";

struct ClassifiedIngestError {
	std::string kind;
	std::string message;	//永続化・通知してよい bounded な文面。文書の本文を含まない

	bool operator==(const ClassifiedIngestError&) const = default;
};

//catch (...) { classify_ingest_error(std::current_exception()); } の形で使う (std::exception でない例外も分類する)
ClassifiedIngestError classify_ingest_error(std::exception_ptr error);

//管理された文面でも、リーダが組み立てる文言には設定由来の絶対パスが入り得る (cannot open source directory: <root>)。
//ingest_failures・logs/ingest.jsonl・Concordia への通知はどれも絶対パスを載せない契約なので basename だけに落とす
std::string redact_paths(std::string_view text);

}
