//embedding/model_registry のテストのケース (TS では reembed のテストの中で確かめている所を、ここで直接見る)。
//SQLite 版と PostgreSQL 版が同じケースを通す。読み込む側が先に Fixture を定義する: registry() が repository を返す
#include "check.hpp"
#include "embedding/types.hpp"

using gn::embedding::ActiveEmbeddingModel;
using gn::embedding::EmbeddingError;

GN_TEST("registers the first configured model and refuses a different one") {
	Fixture f;
	auto registry = f.registry();
	GN_CHECK(!registry.get_active().has_value());
	GN_CHECK((registry.ensure_active("bge-m3", 1024) == ActiveEmbeddingModel{ "bge-m3", 1024 }));
	GN_CHECK((registry.ensure_active("bge-m3", 1024) == ActiveEmbeddingModel{ "bge-m3", 1024 }));
	GN_CHECK_THROWS_WITH(registry.ensure_active("other", 1024), EmbeddingError, "does not match active bge-m3/1024");
}

GN_TEST("activates a new model by deactivating the old one") {
	Fixture f;
	auto registry = f.registry();
	registry.ensure_active("bge-m3", 1024);
	registry.activate("next-model", 1024);
	GN_CHECK((registry.get_active() == std::optional<ActiveEmbeddingModel>(ActiveEmbeddingModel{ "next-model", 1024 })));
	registry.activate("bge-m3", 1024);
	GN_CHECK((registry.get_active() == std::optional<ActiveEmbeddingModel>(ActiveEmbeddingModel{ "bge-m3", 1024 })));
}

