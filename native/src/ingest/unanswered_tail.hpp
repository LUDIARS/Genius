// Domain: session-discard
#pragma once
//transcript の末尾の「人間の答えが無いまま終わった判断」を見つけて切り分ける (src/ingest/unanswered-tail.ts、
//spec/feature/operations.md §14)
//  入力はリーダが整形した会話の turn ("[user]\n..." / "[assistant]\n...") の列。最後の user turn より後ろ (= 末尾) に、
//  人間へ選択・判断を求める ask のマーカー (Lictor のリモート回答のプロトコル、```ask のフェンス) を含む assistant turn が
//  あれば、その末尾は「答えの無い判断」とみなす。
//  判定は保守的に倒す: hook 由来の user の記録なども user turn として数えるので、末尾の直後に何かしら user の記録があれば
//  「答えがあった」側になる。誤って人間の判断を捨てるより、未回答を拾い損ねる方を選ぶ
#include <cstddef>
#include <optional>

#include "readers/source_reader.hpp"

namespace gn::ingest {

struct UnansweredTail {
	std::optional<std::size_t> last_user_turn_index;	//最後の user turn の位置 (0 起点)。user turn が無ければ null (TS 版の -1)
	std::size_t turn_count = 0;

	bool operator==(const UnansweredTail&) const = default;
};

//末尾に答えの無い ask があれば、その位置。本文は持たない (Tier 2 の transcript は全文を持たない)
std::optional<UnansweredTail> find_unanswered_tail(const readers::SourceDocumentContent& content);

//turn の列のうち [start, end) だけを流す、何度でも最初から流せる content。元の content が何度でも流せることに依る
readers::SourceDocumentContent slice_turns(const readers::SourceDocumentContent& content, std::size_t start, std::size_t end);

}
