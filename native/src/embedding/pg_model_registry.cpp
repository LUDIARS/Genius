// Domain: embedding
#include "embedding/pg_model_registry.hpp"

#include "pg/values.hpp"

namespace gn::embedding {

std::optional<ActiveEmbeddingModel> PgEmbeddingModelRegistry::get_active() {
	const auto rows = session_.query("SELECT model, dim FROM embedding_meta WHERE is_active = 1");
	if (rows.size() > 1) throw EmbeddingError("More than one embedding model is active");
	if (rows.empty()) return std::nullopt;
	return ActiveEmbeddingModel{ pg::required_text(rows[0], 0, "model"), static_cast<int>(pg::required_int(rows[0], 1, "dim")) };
}

ActiveEmbeddingModel PgEmbeddingModelRegistry::ensure_active(const std::string& model, int dimension) {
	const auto active = get_active();
	if (!active) {
		pg::Params params;
		params.text(model).integer(dimension);
		session_.execute("INSERT INTO embedding_meta(model, dim, is_active) VALUES ($1, $2, 1)", params.views());
		return { model, dimension };
	}
	if (active->model != model || active->dimension != dimension) {
		throw EmbeddingError("Configured embedding " + model + "/" + std::to_string(dimension) + " does not match active " + active->model +
			"/" + std::to_string(active->dimension));
	}
	return *active;
}

void PgEmbeddingModelRegistry::activate(const std::string& model, int dimension) {
	session_.transaction([&] {
		session_.execute("UPDATE embedding_meta SET is_active = 0 WHERE is_active = 1");
		pg::Params params;
		params.text(model).integer(dimension);
		session_.execute(
			"INSERT INTO embedding_meta(model, dim, is_active) VALUES ($1, $2, 1)\n"
			"ON CONFLICT(model) DO UPDATE SET dim = excluded.dim, is_active = 1",
			params.views());
	});
}

}
