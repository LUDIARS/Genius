// Domain: cards-store
#pragma once
//カードの改訂の記録の型と、DB に依らない規則 (SQLite 版と PostgreSQL 版の repository が同じものを使う)
//  変えた列の名前だけを残し、値は残さない (センシティブな本文を改訂表へ増やさない、operations.md §2)
#include <cstdint>
#include <string>
#include <vector>

namespace gn::cards {

struct CardRevision {
	std::string id;
	std::string card_id;
	std::vector<std::string> changed_fields;
	std::string changed_by;	//"ui" | "api" | "cli"
	std::int64_t changed_at = 0;

	bool operator==(const CardRevision&) const = default;
};

//記録する前に確かめ、changed_by を整えて返す。不正は std::invalid_argument か domain::ValidationError
std::string check_revision_input(const std::string& card_id, const std::vector<std::string>& changed_fields, const std::string& changed_by);
//changed_fields 列の JSON を読む。文字列の配列でなければ std::runtime_error (revision_id を文面に出す)
std::vector<std::string> decode_changed_fields(const std::string& value, const std::string& revision_id);

}
