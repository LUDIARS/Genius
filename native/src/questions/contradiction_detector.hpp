// Domain: active-questioning
#pragma once
//同じ象限のカードの本当の矛盾を探す (src/questions/contradiction-detector.ts の移植、spec/feature/active-questioning.md §1.1、W4b-2)
//  手順は Node 版と同じ: situation だけの埋め込みで象限ごとに近傍を取る → judgment だけの埋め込みの類似度で絞る → 判定で確かめる
//  Node 版との違い: Node 版は近傍の候補を run の間だけの vec0 の一時表で取っていた。C++ 版はメモリの上で同じ候補
//  (象限の中で float32 の正確な L2 距離の近い順に min(件数, 21) 件、自分を含む) を取り、DB に一時表を作らない
//  (ベクトルの次元を 1024 に縛っていたのは vec0 の表のためなので、その検査も持たない)。距離が厳密に等しい候補は id のバイト順
#include <cstdint>
#include <vector>

#include "classify/classifier.hpp"
#include "embedding/types.hpp"
#include "log/warning_sink.hpp"
#include "questions/pg_gap_repository.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

struct ContradictionDetectorOptions {
	embedding::EmbeddingClient& embedder;
	PgGapRepository& gaps;
	classify::Classifier& classifier;
	PgQuestionRepository& questions;
	double situation_similarity_min = 0;	//(0, 1)
	double judgment_similarity_max = 0;		//(0, 1)
	double contradiction_threshold = 0;		//矛盾と判定する確率の下限 (config.classifier.contradictionThreshold)
	log::WarningSink warning_sink;			//空なら stderr
};

class ContradictionDetector {
public:
	//類似度の閾値が (0, 1) の外なら std::invalid_argument
	explicit ContradictionDetector(ContradictionDetectorOptions options);

	//limit が 1 以上の安全な整数でなければ空。走っている最中にもう一度呼ぶと std::logic_error。
	//判定の失敗はその候補を飛ばす (警告だけ出す)。埋め込みの失敗は投げる
	std::vector<GapEvidence> detect(std::int64_t limit);

private:
	bool is_true_contradiction(const ContradictionPair& pair);

	ContradictionDetectorOptions options_;
	bool running_ = false;
};

}
