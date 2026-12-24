// Domain: cards-store
//カード・ベクトル・埋め込みキャッシュの Node 版との互換 (spec/plan/cpp-port.md の W1c)。
//入力は tests/cards/node_compat_cards.json。パスは環境変数で渡す (ctest の fixture):
//  GN_CARDS_FIXTURE … 入力の JSON
//  GN_NODE_CARDS_DB … Node 版 (tests/tools/card-roundtrip.ts write) が入力から書いた DB
//  GN_CPP_CARDS_DB  … この試験が同じ入力から書く DB。後で card-roundtrip.ts compare が Node 版の DB と行を比べる
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <portus/json.hpp>

#include "../check.hpp"
#include "../temp_dir.hpp"
#include "cards/card_repository.hpp"
#include "db/database.hpp"
#include "db/migrate.hpp"
#include "domain/card.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/vector_store.hpp"

namespace {

using gn::domain::CloneCard;
using gn::domain::CreateCardInput;
using gn::embedding::Vector;

constexpr int DIMENSION = 1024;

std::string env_path(const char* name) {
	const char* path = std::getenv(name);
	if (path == nullptr || *path == '\0') throw gn::test::Failure(std::string(name) + " is not set (run this through ctest)");
	return path;
}

struct FixtureCard {
	CreateCardInput input;
	Vector vector;
};

struct Fixture {
	std::int64_t clock = 0;
	std::string model;
	std::vector<FixtureCard> cards;
};

std::optional<std::string> optional_string(const portus::Json& json, std::string_view key) {
	const auto* value = json.find(key);
	if (value == nullptr || value->is_null()) return std::nullopt;
	return value->as_string();
}

//1024 次元の先頭だけに値を入れる (残りは 0)。card-roundtrip.ts の padded と同じ
Vector padded(const portus::Json& head) {
	Vector vector(DIMENSION, 0.0);
	std::size_t index = 0;
	for (const auto& value : head.items()) vector[index++] = value.as_number();
	return vector;
}

Fixture read_fixture() {
	std::ifstream file(env_path("GN_CARDS_FIXTURE"), std::ios::binary);
	if (!file) throw gn::test::Failure("cannot open GN_CARDS_FIXTURE");
	std::ostringstream text;
	text << file.rdbuf();
	const auto json = portus::Json::parse(text.str());
	Fixture fixture;
	fixture.clock = static_cast<std::int64_t>(json.at("clock").as_number());
	fixture.model = json.at("model").as_string();
	for (const auto& entry : json.at("cards").items()) {
		const auto& in = entry.at("input");
		FixtureCard card;
		card.input.domain = in.at("domain").as_string();
		card.input.visibility = in.at("visibility").as_string();
		card.input.category = optional_string(in, "category");
		card.input.situation = in.at("situation").as_string();
		card.input.judgment = in.at("judgment").as_string();
		card.input.rationale = in.at("rationale").as_string();
		for (const auto& tag : in.at("tags").items()) card.input.tags.push_back(tag.as_string());
		card.input.confidence = in.at("confidence").as_number();
		card.input.source_ref = in.at("sourceRef").as_string();
		card.input.source_tier = static_cast<int>(in.at("sourceTier").as_number());
		card.input.decided_by = optional_string(in, "decidedBy");
		card.input.discard_reason = optional_string(in, "discardReason");
		card.vector = padded(entry.at("vector"));
		fixture.cards.push_back(std::move(card));
	}
	if (fixture.cards.empty()) throw gn::test::Failure("GN_CARDS_FIXTURE has no cards");
	return fixture;
}

//card-roundtrip.ts の compatIds と同じ連番
gn::ids::IdFactory compat_ids() {
	return [next = 0]() mutable {
		std::string number = std::to_string(++next);
		return "COMPAT-" + std::string(4 - std::min<std::size_t>(4, number.size()), '0') + number;
	};
}

gn::cards::CardRepository repository(lapilli::sqlite::Database& db, const Fixture& fixture) {
	return gn::cards::CardRepository(db, { compat_ids(), [clock = fixture.clock] { return clock; } });
}

//fixture の DB を壊さないよう、一時ディレクトリに (WAL ごと) 写して開く
lapilli::sqlite::Database open_copy(const gn::test::TempDir& dir) {
	const std::string source = env_path("GN_NODE_CARDS_DB");
	const auto target = dir.file("copy.db");
	for (const char* suffix : { "", "-wal", "-shm" }) {
		const std::filesystem::path from = source + suffix;
		if (std::filesystem::exists(from)) std::filesystem::copy_file(from, target + suffix);
	}
	return gn::db::open_database(target);
}

//保存は float32 なので、読み戻した値は float に丸めた値と比べる
Vector as_float32(const Vector& vector) {
	Vector rounded;
	rounded.reserve(vector.size());
	for (double value : vector) rounded.push_back(static_cast<double>(static_cast<float>(value)));
	return rounded;
}

}

GN_TEST("reads the cards the Node build wrote, field for field") {
	const auto fixture = read_fixture();
	gn::test::TempDir dir;
	auto db = open_copy(dir);
	//同じ入力・同じ時計・同じ id で C++ 版が作るはずのカード (正規化込み) と、Node 版が書いた行を比べる
	auto expected_repo = repository(db, fixture);
	gn::cards::CardRepository reader(db);
	for (const auto& card : fixture.cards) {
		const CloneCard expected = expected_repo.prepare_create(card.input);
		const auto actual = reader.get_by_id(expected.id);
		GN_CHECK(actual.has_value());
		GN_CHECK(*actual == expected);
	}
	GN_CHECK_EQ(reader.count({}), static_cast<std::int64_t>(fixture.cards.size()) - 1);	//捨てたカードは数えない
}

GN_TEST("finds the vectors the Node build stored") {
	const auto fixture = read_fixture();
	gn::test::TempDir dir;
	auto db = open_copy(dir);
	gn::embedding::VectorStore store(db, DIMENSION);
	GN_CHECK_EQ(store.count(), static_cast<std::int64_t>(fixture.cards.size()));
	const auto matches = store.search(fixture.cards[0].vector, 10);
	//捨てたカード (3 枚目) は検索に出ない
	GN_CHECK_EQ(matches.size(), std::size_t{2});
	GN_CHECK_EQ(matches[0].card.id, std::string("COMPAT-0001"));
	GN_CHECK_EQ(matches[0].distance, 0.0);
	GN_CHECK_EQ(matches[1].card.id, std::string("COMPAT-0002"));
}

GN_TEST("reads the embeddings the Node build cached") {
	const auto fixture = read_fixture();
	gn::test::TempDir dir;
	auto db = open_copy(dir);
	gn::cards::CardRepository reader(db);
	gn::embedding::EmbeddingCache cache(db);
	auto expected_repo = repository(db, fixture);
	for (const auto& card : fixture.cards) {
		const auto stored = reader.require_by_id(expected_repo.prepare_create(card.input).id);
		const auto cached = cache.get(fixture.model, DIMENSION, gn::domain::card_embedding_text(stored));
		GN_CHECK(cached.has_value());
		GN_CHECK(*cached == as_float32(card.vector));
	}
}

GN_TEST("writes the same input the Node build writes (compared row by row afterwards)") {
	const auto fixture = read_fixture();
	const std::string target = env_path("GN_CPP_CARDS_DB");
	for (const char* suffix : { "", "-wal", "-shm" }) std::filesystem::remove(target + suffix);
	auto db = gn::db::open_database(target);
	gn::db::run_migrations(db);
	auto cards = repository(db, fixture);
	gn::embedding::VectorStore vectors(db, DIMENSION);
	gn::embedding::EmbeddingCache cache(db, { [clock = fixture.clock] { return clock; } });
	for (const auto& card : fixture.cards) {
		const auto created = cards.create(card.input);
		vectors.upsert(created.id, card.vector);
		cache.set(fixture.model, DIMENSION, gn::domain::card_embedding_text(created), card.vector);
	}
	GN_CHECK_EQ(vectors.count(), static_cast<std::int64_t>(fixture.cards.size()));
}

GN_TEST_MAIN()
