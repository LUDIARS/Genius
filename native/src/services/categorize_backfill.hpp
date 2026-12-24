// Domain: cards-store
#pragma once
//カテゴリの無いカードの埋め戻し (src/services/categorize-backfill.ts の移植、spec/feature/operations.md §1.2、W4b-4)
//  既にある本文 (situation と judgment) を分類するだけで、埋め込みも updated_at も触らない。
//  1 枚の失敗 (LLM の時間切れ・保存の失敗) では止めず、category が NULL のまま残して次の回が拾い直す (Memoria #736)。
//  カードを外へ出してよいかは disclosure で申告するだけで、どこで判定するかは Classifier が決める
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <portus/db.hpp>

#include "classify/classifier.hpp"
#include "domain/category.hpp"

namespace gn::services {

struct CategorizeBackfillOptions {
	std::vector<domain::CardCategory> categories;	//統制語彙。空なら std::invalid_argument
	classify::Classifier& classifier;
	portus::DbPool& pool;
	std::function<void(const std::string& text)> write_stdout;	//進み具合 (改行を含む)。空なら std::invalid_argument
};

struct CategorizeBackfillResult {
	std::int64_t scanned = 0;
	std::int64_t categorized = 0;
	std::int64_t failed = 0;

	bool operator==(const CategorizeBackfillResult&) const = default;
};

class CategorizeBackfillService {
public:
	explicit CategorizeBackfillService(CategorizeBackfillOptions options);

	CategorizeBackfillResult run();

private:
	CategorizeBackfillOptions options_;
	std::vector<classify::ChoiceLabel> labels_;
};

}
