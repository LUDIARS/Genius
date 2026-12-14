#pragma once
//PATCH によるカードの変更の監査記録 (src/cards/card-revision-repository.ts の移植)
//  変えた列の名前だけを残し、値は残さない (センシティブな本文を改訂表へ増やさない、operations.md §2)
#include <cstdint>
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "clock/now_ms.hpp"
#include "ids/ulid.hpp"

namespace gn::cards {

struct CardRevision {
	std::string id;
	std::string card_id;
	std::vector<std::string> changed_fields;
	std::string changed_by;	//"ui" | "api" | "cli"
	std::int64_t changed_at = 0;

	bool operator==(const CardRevision&) const = default;
};

struct CardRevisionRepositoryOptions {
	ids::IdFactory id_factory;
	clock::Clock clock;
};

class CardRevisionRepository {
public:
	explicit CardRevisionRepository(lapilli::sqlite::Database& database, CardRevisionRepositoryOptions options = {});

	CardRevision record(const std::string& card_id, const std::vector<std::string>& changed_fields, const std::string& changed_by);
	//記録した順 (同じミリ秒は rowid の順。ULID はミリ秒の中では順序が乱数なので使わない)
	std::vector<CardRevision> list_by_card(const std::string& card_id);

private:
	lapilli::sqlite::Database& database_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
};

}
