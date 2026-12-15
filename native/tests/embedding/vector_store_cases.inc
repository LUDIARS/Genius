//test/vector-store.test.ts の移植 (ケース名は TS の it('…') と同じ)。SQLite 版 (vec0) と PostgreSQL 版 (pgvector) が同じケースを通す。
//読み込む側が先に Fixture を定義する: cards・vectors・make(domain, visibility, name, confidence)・make_store(dimension)
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "check.hpp"
#include "embedding/types.hpp"

using gn::embedding::Vector;

namespace {

Vector vector(double first, double second) {
	Vector value(1024, 0.0);
	value[0] = first;
	value[1] = second;
	return value;
}

std::vector<std::string> ids(const std::vector<gn::embedding::VectorMatch>& matches) {
	std::vector<std::string> out;
	for (const auto& m : matches) out.push_back(m.card.id);
	return out;
}

}

GN_TEST("returns real vec0 KNN order and applies quadrant filters") {
	Fixture f;
	const auto work = f.make("work", "public", "work", 0.9);
	const auto hobby = f.make("hobby", "public", "hobby", 0.8);
	f.vectors.upsert(work.id, vector(1, 0));
	f.vectors.upsert(hobby.id, vector(0, 1));
	GN_CHECK((ids(f.vectors.search(vector(0.9, 0.1), 2)) == std::vector<std::string>{ work.id, hobby.id }));
	gn::embedding::VectorSearchFilters filters;
	filters.domain = "hobby";
	GN_CHECK((ids(f.vectors.search(vector(0.9, 0.1), 2, filters)) == std::vector<std::string>{ hobby.id }));
}

GN_TEST("excludes superseded cards and enforces k") {
	Fixture f;
	const auto first = f.make("work", "sensitive", "first", 1);
	const auto second = f.make("work", "sensitive", "second", 1);
	f.vectors.upsert(first.id, vector(1, 0));
	f.vectors.upsert(second.id, vector(0.8, 0.2));
	gn::domain::CardPatch patch;
	patch.superseded_by = std::optional<std::string>(second.id);
	f.cards.update(first.id, patch);
	const auto matches = f.vectors.search(vector(1, 0), 1);
	GN_CHECK_EQ(matches.size(), std::size_t{ 1 });
	GN_CHECK_EQ(matches[0].card.id, second.id);
}

GN_TEST("replaces a card vector rather than adding duplicates") {
	Fixture f;
	const auto card = f.make("work", "public", "one", 1);
	f.vectors.upsert(card.id, vector(1, 0));
	f.vectors.upsert(card.id, vector(0, 1));
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 1 });
	GN_CHECK_EQ(f.vectors.search(vector(0, 1), 1)[0].card.id, card.id);
}

//--- C++ 版で足したケース ---

GN_TEST("rejects bad dimensions, non-finite values and k before touching vec0") {
	Fixture f;
	GN_CHECK_THROWS_WITH(f.make_store(768), gn::embedding::EmbeddingError, "1024-dimensional");
	GN_CHECK_THROWS_WITH(f.vectors.insert("card-x", Vector(3, 0.0)), gn::embedding::EmbeddingError, "dimension mismatch");
	Vector bad = vector(1, 0);
	bad[5] = std::numeric_limits<double>::quiet_NaN();
	GN_CHECK_THROWS_WITH(f.vectors.insert("card-x", bad), gn::embedding::EmbeddingError, "embedding[5] must be a finite number");
	GN_CHECK_THROWS_WITH(f.vectors.search(vector(1, 0), 0), gn::embedding::EmbeddingError, "k must be a positive integer");
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 0 });
}

GN_TEST("rolls back the delete when the replacement vector is rejected inside upsert") {
	Fixture f;
	const auto card = f.make("work", "public", "one", 1);
	f.vectors.upsert(card.id, vector(1, 0));
	//insert の中で落ちる値 (card_id の検査は通る、ベクトルの検査で落ちる)
	GN_CHECK_THROWS(f.vectors.upsert(card.id, Vector(2, 0.0)));
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 1 });
}


//--- SQLite 版と PostgreSQL 版で結果が揃うことを見るケース (C++ 版で足した) ---

GN_TEST("returns float32 L2 distances and fills k from active cards only") {
	Fixture f;
	const auto near = f.make("work", "public", "near", 1);
	const auto far = f.make("work", "public", "far", 1);
	const auto retired = f.make("work", "public", "retired", 1);
	f.vectors.upsert(near.id, vector(3, 4));
	f.vectors.upsert(far.id, vector(6, 8));
	f.vectors.upsert(retired.id, vector(0, 0.5));
	gn::domain::CardPatch retire;
	retire.retired = true;
	f.cards.update(retired.id, retire);
	const auto matches = f.vectors.search(vector(0, 0), 2);
	GN_CHECK((ids(matches) == std::vector<std::string>{ near.id, far.id }));
	GN_CHECK(std::abs(matches[0].distance - 5.0) < 1e-6);
	GN_CHECK(std::abs(matches[1].distance - 10.0) < 1e-6);
	GN_CHECK(f.vectors.remove(far.id));
	GN_CHECK(!f.vectors.remove(far.id));
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 2 });
}
