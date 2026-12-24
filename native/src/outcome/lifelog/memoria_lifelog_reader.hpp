// Domain: judgment-outcome
#pragma once
//判断の後の行動ログを Memoria から集める (spec/feature/outcome-lifelog.md §3)
//  期間はローカルの日付で 1 日ずつ読む。読める種類は全部読み、API が無い (404)・期間中のデータが 1 件も無い種類は
//  skipped_kinds に入れて返す (黙って減らさない)。API のエラーは LifelogReadError で全体を止める
//  読まない API と理由:
//    - /api/visits/*: Memoria では web の閲覧の候補で、場所の訪問ではない。読むだけで Memoria が外へページの情報を
//      取りに行くものもある (unsaved)。見たサイトは /api/worklog/browsing で足りる
//    - /api/trends/github: Memoria が GitHub へ問い合わせる。コミットは activity/events にある
//    - /api/trends の残り (分類・語・ドメイン): 期間を区切れず、判断の前後を比べられない
#include <string>
#include <vector>

#include "outcome/lifelog/lifelog_event.hpp"
#include "outcome/lifelog/memoria_lifelog_client.hpp"

namespace gn::outcome {

class MemoriaLifelogReader {
public:
	explicit MemoriaLifelogReader(MemoriaLifelogClientOptions options);

	//now は trends の遡る日数を数えるため (Memoria の API は「今日から N 日」しか受けない)。from > to は std::invalid_argument
	LifelogCollection collect(const LifelogPeriod& period, std::int64_t now) const;

private:
	MemoriaLifelogClient client_;
};

}
