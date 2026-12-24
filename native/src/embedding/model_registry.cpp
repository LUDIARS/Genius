// Domain: embedding
#include "embedding/model_registry.hpp"

#include <vector>

#include "db/savepoint.hpp"

namespace gn::embedding {

std::optional<ActiveEmbeddingModel> EmbeddingModelRegistry::get_active() {
	auto statement = database_.prepare("SELECT model, dim FROM embedding_meta WHERE is_active = 1");
	std::vector<ActiveEmbeddingModel> rows;
	statement.for_each([&](const lapilli::sqlite::Statement& row) {
		rows.push_back({ row.column_text(0), static_cast<int>(row.column_int64(1)) });
	});
	if (rows.size() > 1) throw EmbeddingError("More than one embedding model is active");
	if (rows.empty()) return std::nullopt;
	return rows.front();
}

ActiveEmbeddingModel EmbeddingModelRegistry::ensure_active(const std::string& model, int dimension) {
	const auto active = get_active();
	if (!active) {
		auto statement = database_.prepare("INSERT INTO embedding_meta(model, dim, is_active) VALUES (?, ?, 1)");
		statement.bind_all(model, static_cast<std::int64_t>(dimension));
		statement.run();
		return { model, dimension };
	}
	if (active->model != model || active->dimension != dimension) {
		throw EmbeddingError("Configured embedding " + model + "/" + std::to_string(dimension) + " does not match active " + active->model +
			"/" + std::to_string(active->dimension));
	}
	return *active;
}

void EmbeddingModelRegistry::activate(const std::string& model, int dimension) {
	db::Savepoint transaction(database_);
	database_.prepare("UPDATE embedding_meta SET is_active = 0 WHERE is_active = 1").run();
	auto statement = database_.prepare(
		"INSERT INTO embedding_meta(model, dim, is_active) VALUES (?, ?, 1)\n"
		"ON CONFLICT(model) DO UPDATE SET dim = excluded.dim, is_active = 1");
	statement.bind_all(model, static_cast<std::int64_t>(dimension));
	statement.run();
	transaction.commit();
}

}
