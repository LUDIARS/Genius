// Domain: judgment-outcome
#pragma once
//判断の席と、席の提案 (src/domain/seat.ts)。統制語彙は migration 011 の CHECK もここを正本にする
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace gn::domain {

//MUSA 処理設計 §7 の 9 席 (§7-D でスクラムマスターと現場ディレクションは team に統合済み)
inline constexpr std::array<std::string_view, 9> JUDGMENT_SEATS = {
	"quality", "team", "pm", "adjuster", "engagement", "po", "ad", "architecture", "devops",
};

//各席が答える 1 つの問い (§7-B)。判定の backend へはこの文だけを渡す (席の内部事情は渡さない)。並びは JUDGMENT_SEATS と同じ
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 9> JUDGMENT_SEAT_QUESTIONS = { {
	{ "quality", "品質 (QA / 審美眼 / 表現判定): これは出せる品質か (ship / fix-first / reject、表現レーティング)" },
	{ "team", "チームを回す (課題整理 / スプリント / 割当 / 成果物の受入 / 判断の学習): 何が詰まっていて、誰に何を作らせ、出来たものを通すか" },
	{ "pm", "PM (スケジュール / コスト / 枠内に納める): いつまでに、いくらで、何を削れば枠に納まるか" },
	{ "adjuster", "アジャスター (アセット / 文言 / 設定の選択): この相手・この場面には、候補のどれが適切か" },
	{ "engagement", "エンゲージメント / KPI 予測 (継続 / 未来予測): ユーザーは続けるか、どこで離れるか、次に何が起きるか" },
	{ "po", "PO / プロデューサー (事業判断 / 事業リスク): この企画を続けるか、枠をいくらにするか、出して事業上の問題はないか" },
	{ "ad", "広告 / 宣伝 (獲得): 誰に、何を、どう伝えて獲得するか" },
	{ "architecture", "アーキテクチャ + 物語 (どう作るか): この設計で行くか、既存を使うか、負債をいつ返すか、物語の構造は一貫しているか" },
	{ "devops", "DevOps / 運営 (出荷 / ロールバック / インシデント): 今出すか、戻すか、止めるか" },
} };

//提案だけが使う「どの席にも当たらない」ラベル。席ではないので JUDGMENT_SEATS に入れず、保存は seat = NULL
inline constexpr std::string_view NO_SEAT_LABEL = "none";

inline constexpr std::array<std::string_view, 3> SEAT_PROPOSAL_STATUSES = { "proposed", "confirmed", "rejected" };

//席の提案 1 件。確定は人間が行う
struct SeatProposal {
	std::string card_id;
	std::optional<std::string> proposed_seat;	//null = 「どの席にも当たらない」という提案
	double confidence = 1;						//判定の backend の確信度 (0〜1)。テキスト LLM は 1 固定
	std::string status;							//SEAT_PROPOSAL_STATUSES
	std::optional<std::string> decided_seat;	//null のまま confirmed = 「席なし」を人間が認めた
	std::optional<std::string> decided_by;
	std::optional<std::int64_t> decided_at;
	std::int64_t created_at = 0;

	bool operator==(const SeatProposal&) const = default;
};

//カードに確定した席 (card_seats の 1 行)
struct CardSeat {
	std::string card_id;
	std::string seat;	//JUDGMENT_SEATS
	std::string confirmed_by;
	std::int64_t confirmed_at = 0;

	bool operator==(const CardSeat&) const = default;
};

//人間の確定操作 (seatDecisionSchema)。confirm の seat は 省略 (提案どおり) / null (席なし) / 席 の 3 通り
struct SeatDecision {
	std::string action;	//"confirm" | "reject"
	std::optional<std::optional<std::string>> seat;
	std::string decided_by;
};

}
