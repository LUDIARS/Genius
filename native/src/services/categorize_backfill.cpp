// Domain: cards-store
#include "services/categorize_backfill.hpp"

#include <optional>
#include <stdexcept>
#include <utility>

#include "log/exception_type_name.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::services {
namespace {

struct UncategorizedCard {
	std::string id;
	std::string situation;
	std::string judgment;
	std::string visibility;
};

//1 回に受ける行。本文は 1 枚で最大 100 KiB ほどなので、結果の上限 (16 MiB) に収まる数にする
constexpr std::int64_t PAGE_ROWS = 100;

//id のバイト順 (SQLite 版の ORDER BY id と同じ)。1 つの snapshot で読み、途中で足されたカードを混ぜない
std::vector<UncategorizedCard> read_uncategorized(portus::DbPool& pool) {
	pg::Session session(pool);
	return session.transaction([&] {
		session.execute("SET TRANSACTION ISOLATION LEVEL REPEATABLE READ, READ ONLY");
		std::vector<UncategorizedCard> cards;
		while (true) {
			pg::Params params;
			params.text(cards.empty() ? std::string() : cards.back().id).integer(PAGE_ROWS);
			const auto rows = session.query(
				"SELECT id, situation, judgment, visibility FROM clone_cards\n"
				" WHERE category IS NULL AND id COLLATE \"C\" > $1 ORDER BY id COLLATE \"C\" ASC LIMIT $2",
				params.views());
			for (const auto& row : rows) {
				cards.push_back({ pg::required_text(row, 0, "id"), pg::required_text(row, 1, "situation"), pg::required_text(row, 2, "judgment"),
					pg::required_text(row, 3, "visibility") });
			}
			if (rows.size() < static_cast<std::size_t>(PAGE_ROWS)) return cards;
		}
	});
}

//分類している間に別の経路がカテゴリを付けていたら書かない (false)。updated_at は変えない: 注釈を足すだけで本文の編集ではない
bool write_category(portus::DbPool& pool, const std::string& id, const std::string& category) {
	pg::Session session(pool);
	return session.query("UPDATE clone_cards SET category = $1 WHERE id = $2 AND category IS NULL RETURNING id", { category, id }).size() == 1;
}

//語彙と出力の形の指示は Classifier が組み立てるので、ここは分類の意図だけを述べる
std::string build_instructions() {
	return "Classify a judgment card into exactly one category of a controlled vocabulary.\n"
		"If no category clearly fits, use \"" + std::string(domain::FALLBACK_CATEGORY) + "\".";
}

}

CategorizeBackfillService::CategorizeBackfillService(CategorizeBackfillOptions options) : options_(std::move(options)) {
	if (options_.categories.empty()) throw std::invalid_argument("categorize requires a non-empty category vocabulary");
	if (!options_.write_stdout) throw std::invalid_argument("categorize requires a progress writer");
	for (const auto& category : options_.categories) labels_.push_back({ category.name, category.description });
}

CategorizeBackfillResult CategorizeBackfillService::run() {
	const auto cards = read_uncategorized(options_.pool);
	const std::string total = std::to_string(cards.size());
	options_.write_stdout("[categorize] " + total + " card(s) without a category\n");

	CategorizeBackfillResult result{ .scanned = static_cast<std::int64_t>(cards.size()), .categorized = 0, .failed = 0 };
	const std::string instructions = build_instructions();
	for (std::size_t i = 0; i < cards.size(); ++i) {
		const auto& card = cards[i];
		const std::string progress = "[categorize] " + std::to_string(i + 1) + "/" + total + " " + card.id;
		std::string label;
		bool written = false;
		try {
			classify::ChoiceRequest request;
			request.purpose = classify::ClassifyPurpose::categorize;
			request.instructions = instructions;
			request.evidence.set("situation", card.situation);
			request.evidence.set("judgment", card.judgment);
			request.disclosure = card.visibility == "public" ? classify::Disclosure::public_ : classify::Disclosure::local_only;
			request.labels = labels_;
			label = options_.classifier.choice(request).label;
			written = write_category(options_.pool, card.id, label);
		} catch (...) {
			result.failed += 1;
			options_.write_stdout(progress + " failed (" + log::exception_type_name(std::current_exception()) + "); skipping\n");
			continue;
		}
		if (written) result.categorized += 1;
		options_.write_stdout(progress + " -> " + label + (written ? "" : " (skipped: categorized concurrently)") + "\n");
	}
	options_.write_stdout("[categorize] done: " + std::to_string(result.categorized) + "/" + total + " card(s) categorized" +
		(result.failed == 0 ? std::string() : ", " + std::to_string(result.failed) + " failed (left NULL for the next run)") + "\n");
	return result;
}

}
