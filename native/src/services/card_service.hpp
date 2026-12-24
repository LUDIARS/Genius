// Domain: cards-store
#pragma once
//カードの読み書きの service (src/services/card-service.ts の移植、W4b-4)
//  埋め込みと公開の確認を通してから、カードとベクトルを 1 つの transaction で書く。questions の回答の処理が使うカードの口
//  (QuestionCardPort) と、蒸留の保存先 (PgDistillationCardGateway) の実体
//  - 呼び出しごとに pool から接続を借り、LLM と埋め込みを待つ間は返しておく (数分待つことがあり、持ったままだと pool が尽きる)。
//    別々のスレッドから同時に呼んでよい (embedder と gate も同時に呼ばれてよいものを渡す)
//  - Node 版が BEGIN IMMEDIATE で書く所は lock_card_store で 1 本ずつ流す
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <portus/db.hpp>

#include "cards/card_group_cache.hpp"
#include "cards/card_revision.hpp"
#include "cards/card_rules.hpp"
#include "cards/supersede_chain.hpp"
#include "clock/now_ms.hpp"
#include "distill/public_card_gate.hpp"
#include "domain/card.hpp"
#include "embedding/types.hpp"
#include "ids/ulid.hpp"
#include "pg/session.hpp"
#include "questions/question_card_port.hpp"

namespace gn::services {

//手で足すカード (POST /cards)。source_ref の省略は "manual:<ULID>"、source_tier の省略は 1
struct ManualCardInput : domain::DistilledCard {
	std::optional<std::string> source_ref;
	std::optional<int> source_tier;
};

//参照で受け取るものは service より長く生きること
struct CardServiceOptions {
	portus::DbPool& pool;
	embedding::EmbeddingClient& embedder;
	distill::PublicCardGate& public_card_gate;
	ids::IdFactory id_factory{};	//空なら ULID
	clock::Clock clock{};			//空なら now_ms
	cards::CardGroupCacheOptions group_cache{};
};

// Thread-safety: thread-safe。変わる状態は groups_ だけで、groups_mutex_ で守る。DB は呼び出しごとに接続を 1 本借りる。
class CardService final : public questions::QuestionCardPort {
public:
	explicit CardService(CardServiceOptions options);

	//頻出条件だけキャッシュから返す (spec/feature/operations.md §10)。版は別の接続の commit でも変わるので、更新の後は必ず読み直す
	//@implements SPEC-GENIUS-CARD-GROUP-CACHE
	std::vector<domain::CloneCard> list(const cards::CardListFilters& filters);
	std::optional<domain::CloneCard> get(const std::string& id) override;
	std::optional<cards::SupersedeChain> supersede_chain(const std::string& id);
	std::int64_t count(const cards::CardCountOptions& options = {});
	std::vector<cards::CardRevision> list_revisions(const std::string& card_id);

	domain::CloneCard create_manual(const ManualCardInput& input);
	//save_with_embedding と同じ (QuestionCardPort)
	domain::CloneCard create(const domain::CreateCardInput& input) override;
	//同じ source_ref のカードがあればそれを返す (取り込み直しは冪等)。無ければ公開の確認を通して保存する
	domain::CloneCard save_with_embedding(const domain::CreateCardInput& input);
	//PublicCardGate がこの内容そのものを確かめた後にだけ呼ぶ
	domain::CloneCard save_checked_with_embedding(const domain::CreateCardInput& input);
	//置き換えのカードを保存し、前のカードを退かせる (1 つの transaction)。前のカードがもう別のカードに置き換えられていれば std::runtime_error
	domain::CloneCard replace_checked_with_embedding(const domain::CreateCardInput& input, const std::string& superseded_card_id);

	//無ければ nullopt。sensitive → public を公開の確認が断れば CardPromotionRejectedError (何も書かない)
	std::optional<domain::CloneCard> patch(const std::string& id, const domain::CardPatch& patch, const std::string& changed_by) override;
	void mark_superseded(const std::string& card_id, const std::string& replacement_id);

private:
	embedding::Vector embed_card(const domain::DistilledCard& card, const char* missing_message);
	std::optional<domain::CloneCard> find_by_source_ref(pg::Session& session, const std::string& source_ref);
	void insert_with_vector(pg::Session& session, const domain::CloneCard& card, const embedding::Vector& vector);
	//ここで見るのは置き換えのつながりだけ。退役したカードも後から置き換えられる (operations.md §5)
	void link_superseded(pg::Session& session, const std::string& card_id, const std::string& replacement_id);

	portus::DbPool& pool_;
	embedding::EmbeddingClient& embedder_;
	distill::PublicCardGate& public_card_gate_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
	std::mutex groups_mutex_;
	cards::CardGroupCache groups_;
};

}
