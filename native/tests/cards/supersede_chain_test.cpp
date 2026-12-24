// Domain: cards-store
//cards/supersede_chain の C++ 版のテスト (TS では API のテストの中で確かめている所を、ここで直接見る)
#include <string>
#include <vector>

#include "cards/card_repository.hpp"
#include "cards/supersede_chain.hpp"
#include "check.hpp"
#include "migrated_db.hpp"

using gn::cards::CardRepository;
using gn::cards::resolve_supersede_chain;
using gn::cards::SupersedeChainSource;
using gn::domain::CardPatch;
using gn::domain::CloneCard;

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	int id = 0;
	std::int64_t now = 100;
	CardRepository repository{ database, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };

	SupersedeChainSource source() {
		return { [this](const std::string& card_id) { return repository.get_by_id(card_id); },
			[this](const std::string& card_id) { return repository.list_superseded_by_card_id(card_id); } };
	}

	CloneCard make(const std::string& ref) {
		gn::domain::CreateCardInput in;
		in.domain = "work";
		in.visibility = "public";
		in.situation = "situation " + ref;
		in.judgment = "judgment";
		in.rationale = "rationale";
		in.confidence = 0.5;
		in.source_ref = "memory:" + ref;
		return repository.create(in);
	}

	void supersede(const std::string& old_id, const std::string& new_id) {
		CardPatch patch;
		patch.superseded_by = std::optional<std::string>(new_id);
		repository.update(old_id, patch);
	}
};

std::vector<std::string> ids(const std::vector<CloneCard>& cards) {
	std::vector<std::string> out;
	for (const auto& c : cards) out.push_back(c.id);
	return out;
}

}

GN_TEST("walks replacements forward and every predecessor backward, oldest first") {
	Fixture f;
	const auto a = f.make("a");
	const auto b = f.make("b");
	const auto c = f.make("c");
	const auto d = f.make("d");
	f.supersede(a.id, c.id);	//a と b が c に置き換わり、c が d に置き換わる
	f.supersede(b.id, c.id);
	f.supersede(c.id, d.id);

	const auto chain = resolve_supersede_chain(f.source(), c.id);
	GN_CHECK(chain.has_value());
	GN_CHECK_EQ(chain->card.id, c.id);
	GN_CHECK((ids(chain->supersedes) == std::vector<std::string>{ a.id, b.id }));
	GN_CHECK((ids(chain->superseded_by) == std::vector<std::string>{ d.id }));

	const auto from_d = resolve_supersede_chain(f.source(), d.id);
	GN_CHECK((ids(from_d->supersedes) == std::vector<std::string>{ a.id, b.id, c.id }));
	GN_CHECK(from_d->superseded_by.empty());
}

GN_TEST("returns nothing for an unknown card and stops on a legacy cycle") {
	Fixture f;
	GN_CHECK(!resolve_supersede_chain(f.source(), "missing").has_value());
	const auto a = f.make("a");
	const auto b = f.make("b");
	//書き込みの検査を通らない古い行の循環を直接作る
	f.database.exec("UPDATE clone_cards SET superseded_by = 'card-2' WHERE id = 'card-1'");
	f.database.exec("UPDATE clone_cards SET superseded_by = 'card-1' WHERE id = 'card-2'");
	const auto chain = resolve_supersede_chain(f.source(), a.id);
	GN_CHECK((ids(chain->superseded_by) == std::vector<std::string>{ b.id }));
	GN_CHECK((ids(chain->supersedes) == std::vector<std::string>{ b.id }));
}

GN_TEST_MAIN()
