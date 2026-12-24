// Domain: session-discard
#pragma once
//終わったセッションの「人間の答えが無い判断」を学習へ入れない (src/ingest/ended-session-distiller.ts、operations.md §14、
//SPEC-GENIUS-ENDED-SESSION-DISCARD)
//  文書が次の 3 つを全部満たすときだけ振る舞いを変える。1 つでも欠ければ今までどおり全文を普通の蒸留へ渡す。
//  1. リーダが Concordia の session id を特定できた (metadata.concordiaSessionId が文字列)
//  2. transcript の末尾 (最後の user turn より後) に答えの無い ask がある
//  3. Concordia が GET /v1/sessions/:id でそのセッションを終端の状態と答えた (届かない・未登録・想定外は「確かめられない」で
//     discard しない)
//  満たしたときは、最後の user turn までを普通に蒸留し、末尾だけを discarded として保存する。返すのは普通に蒸留した方の結果
#include "distill/distillation_service.hpp"
#include "ingest/ingest_ports.hpp"
#include "log/warning_sink.hpp"
#include "sessions/session_status.hpp"

namespace gn::ingest {

//普通の蒸留と、最初から discarded として保存する蒸留の両方を持つ蒸留器 (DistillationService を包む)
class DiscardCapableDistiller : public DocumentDistiller {
public:
	virtual distill::DiscardedDistillationResult distill_discarded(const readers::SourceDocument& document, const std::string& reason) = 0;
};

struct EndedSessionDistillerOptions {
	DiscardCapableDistiller& inner;
	sessions::SessionStatusLookup& sessions;
	log::WarningSink warning_sink;
};

class EndedSessionDistiller final : public DocumentDistiller {
public:
	explicit EndedSessionDistiller(EndedSessionDistillerOptions options);

	distill::DistillationResult distill(const readers::SourceDocument& document) override;

private:
	DiscardCapableDistiller& inner_;
	sessions::SessionStatusLookup& sessions_;
	log::WarningSink warn_;
};

}
