// Domain: service-runtime
#pragma once
//Genius の組み立て (src/runtime/create-runtime.ts の移植、W5b)。設定・PostgreSQL・Ollama・LLM・service・ingest をつなぎ、HTTP の
//ApiApp を持つ。順は Node 版と同じ: 設定 → マイグレーション → 埋め込みのモデルの登録と準備の確認 → LLM の準備の確認 → service → ingest。
//準備の確認に落ちた最初のモデルは登録しない (設定を直した次の起動で、embedding_meta を直さずに使えるように)
//  無効な連携 (Concordia・Elegantia・query_log・行動ログ) は、理由を 1 行ずつ警告に出す (黙って片方だけ動かさない)
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>

#include <portus/db.hpp>

#include "api/app.hpp"
#include "clock/now_ms.hpp"
#include "config/load_config.hpp"
#include "distill/distill_llm.hpp"
#include "embedding/types.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"

namespace gn::ingest {
class IngestService;
}
namespace gn::outcome {
class OutcomeProposer;
}

namespace gn::runtime {

//接続の数: 長い呼び出し (回答・席の提案づくり) が 2 本 × (持ち続ける 1 本 + カードの保存などで借りる 1 本)、ingest の後の処理が同じく
//2 本、サービス間の接続のチェーンの記録と、並べて進める source の分が 2 本、残りが短い読み書き用
inline constexpr std::size_t RUNTIME_POOL_CAPACITY = 14;

struct RuntimeOptions {
	config::LoadConfigOptions config{};
	bool check_readiness = true;	//false なら Ollama と LLM の準備を確かめない
	bool build_stale = false;
	std::unique_ptr<portus::DbPool> pool{};	//空なら GENIUS_DATABASE_URL から作る
	std::unique_ptr<distill::DistillLlm> llm{};	//空なら設定から作る
	net::Fetch fetch{};	//埋め込み・Concordia・Elegantia・Memoria への HTTP。空なら portus::fetch
	//秘匿値。Concordia (C++ 版) の知らせの口の鍵。あれば、取り込みの知らせをそこへ送り、質問は Concordia に出さない
	std::string concordia_client_token{};
	clock::Clock clock{};
	log::WarningSink warning_sink{};	//空なら stderr
};

class GeniusRuntime {
public:
	explicit GeniusRuntime(RuntimeOptions options = {});
	~GeniusRuntime();	//走っている ingest の run が終わるのを待つ
	GeniusRuntime(const GeniusRuntime&) = delete;
	GeniusRuntime& operator=(const GeniusRuntime&) = delete;

	const config::LoadedGeniusConfig& config() const;
	const api::ApiApp& app() const;
	const api::ApiServices& services() const;
	embedding::EmbeddingClient& embedder();
	ingest::IngestService& ingest();
	portus::DbPool& pool();
	//行動ログからの案づくり。設定で無効なら nullptr
	outcome::OutcomeProposer* outcome_proposer();
	//走っている ingest の run が終わるのを待つ
	void wait_for_idle();
	//前のプロセスが残した ingest の run を閉じる。待ち受けのポートを取ってから呼ぶ (ingest_service.hpp)
	std::size_t close_interrupted_runs();

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}
