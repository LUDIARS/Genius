// Domain: cards-store
#pragma once
//カテゴリの統制語彙の読み書きの PostgreSQL 版 (categories/category_repository の SQLite 版と同じ約束、PG-b)
//  名前の昇順は COLLATE "C" (SQLite の BINARY と同じバイト順)
#include <span>
#include <string>
#include <vector>

#include "categories/category_repository.hpp"
#include "clock/now_ms.hpp"
#include "domain/category.hpp"
#include "pg/session.hpp"

namespace gn::categories {

class PgCategoryRepository {
public:
	explicit PgCategoryRepository(pg::Session& session, CategoryRepositoryOptions options = {});

	std::vector<domain::CardCategory> list();
	//既にあれば CategoryExistsError
	domain::CardCategory create(const domain::CreateCategoryInput& input);
	std::vector<std::string> find_unknown(std::span<const std::string> names);

private:
	pg::Session& session_;
	clock::Clock clock_;
};

}
