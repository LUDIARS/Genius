// Domain: cards-store
#pragma once
//PATCH によるカードの変更の監査記録の PostgreSQL 版 (cards/card_revision_repository の SQLite 版と同じ約束、PG-b)
//  同じミリ秒の中は記録した順 (v14 の seq。SQLite 版の rowid に当たる)
#include <string>
#include <vector>

#include "cards/card_revision.hpp"
#include "clock/now_ms.hpp"
#include "ids/ulid.hpp"
#include "pg/session.hpp"

namespace gn::cards {

struct PgCardRevisionRepositoryOptions {
	ids::IdFactory id_factory;
	clock::Clock clock;
};

class PgCardRevisionRepository {
public:
	explicit PgCardRevisionRepository(pg::Session& session, PgCardRevisionRepositoryOptions options = {});

	CardRevision record(const std::string& card_id, const std::vector<std::string>& changed_fields, const std::string& changed_by);
	std::vector<CardRevision> list_by_card(const std::string& card_id);

private:
	pg::Session& session_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
};

}
