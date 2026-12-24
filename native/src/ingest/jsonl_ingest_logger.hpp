// Domain: ingest-pipeline
#pragma once
//logs/ingest.jsonl へ 1 行ずつ足す logger (src/ingest/jsonl-ingest-logger.ts)
//  ファイルの書き込みが返らなくなる劣化 (Memoria #735: 追記が返らず retry の run が 19 時間止まった) に備え、書き込みは専用の
//  スレッドが行い、append はそれを上限つきで待つ。時間切れ・失敗はその行を諦めて警告に出し (黙って捨てない)、ingest は止めない。
//  - 時間切れの行がまだ書かれていなければ、書かずに捨てる
//  - 書いている途中で時間切れになった行は止められない (Node 版も fs の書き込みは止められない)。そのスレッドは置き去りにして、
//    後ろの行のために新しい書き込みのスレッドを立てる (詰まった書き込みが後ろの行を塞がない、Node 版のチェーンを進めるのと同じ)
//  - 置き去りの書き込みが後で失敗したら警告に出す。logger を壊した後は警告を出さない
//  書き込みのスレッドは logger の外の共有の状態だけを使うので、logger は置き去りのスレッドを待たずに壊せる
#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "ingest/ingest_ports.hpp"
#include "log/warning_sink.hpp"

namespace gn::ingest {

//1 行を書く。失敗なら投げる
using IngestLogWrite = std::function<void(const std::string& path, const std::string& line)>;

struct JsonlIngestLoggerOptions {
	std::chrono::milliseconds append_timeout{ 5000 };
	log::WarningSink warning_sink{};
	IngestLogWrite write_line{};	//テスト用。既定は親のディレクトリを作って追記する
};

class JsonlIngestLogger final : public IngestLogger {
public:
	//append_timeout が 0 以下なら std::invalid_argument
	explicit JsonlIngestLogger(std::string path, JsonlIngestLoggerOptions options = {});
	~JsonlIngestLogger() override;
	JsonlIngestLogger(const JsonlIngestLogger&) = delete;
	JsonlIngestLogger& operator=(const JsonlIngestLogger&) = delete;

	//投げない (書けなかったことは警告に出す)
	void append(const IngestLogEntry& entry) override;

	struct Shared;

private:
	std::shared_ptr<Shared> shared_;
};

}
