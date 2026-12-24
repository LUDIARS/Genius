// Domain: cards-store
#pragma once
//カテゴリの統制語彙の読み書き (src/categories/category-repository.ts の移植)
//  card_categories 表が「どのカテゴリがあるか」の唯一の正本 (operations.md §1.1)。ほかの名前の一覧を正としない
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "clock/now_ms.hpp"
#include "domain/category.hpp"

namespace gn::categories {

class CategoryExistsError : public std::runtime_error {
public:
	explicit CategoryExistsError(const std::string& name) : std::runtime_error("Category already exists: " + name) {}
};

struct CategoryRepositoryOptions {
	clock::Clock clock;
};

class CategoryRepository {
public:
	explicit CategoryRepository(lapilli::sqlite::Database& database, CategoryRepositoryOptions options = {});

	std::vector<domain::CardCategory> list();	//名前の昇順
	//名前・説明を検証して足す。既にあれば CategoryExistsError
	domain::CardCategory create(const domain::CreateCategoryInput& input);
	//語彙に無い名前を、渡した順で返す
	std::vector<std::string> find_unknown(std::span<const std::string> names);

private:
	lapilli::sqlite::Database& database_;
	clock::Clock clock_;
};

}
