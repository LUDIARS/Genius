//embedding/model_registry の C++ 版のテスト (TS では reembed のテストの中で確かめている所を、ここで直接見る)
#include "check.hpp"
#include "embedding/model_registry.hpp"
#include "migrated_db.hpp"

using gn::embedding::ActiveEmbeddingModel;
using gn::embedding::EmbeddingError;
using gn::embedding::EmbeddingModelRegistry;

GN_TEST("registers the first configured model and refuses a different one") {
	auto database = gn::test::migrated_database();
	EmbeddingModelRegistry registry(database);
	GN_CHECK(!registry.get_active().has_value());
	GN_CHECK((registry.ensure_active("bge-m3", 1024) == ActiveEmbeddingModel{ "bge-m3", 1024 }));
	GN_CHECK((registry.ensure_active("bge-m3", 1024) == ActiveEmbeddingModel{ "bge-m3", 1024 }));
	GN_CHECK_THROWS_WITH(registry.ensure_active("other", 1024), EmbeddingError, "does not match active bge-m3/1024");
}

GN_TEST("activates a new model by deactivating the old one") {
	auto database = gn::test::migrated_database();
	EmbeddingModelRegistry registry(database);
	registry.ensure_active("bge-m3", 1024);
	registry.activate("next-model", 1024);
	GN_CHECK((registry.get_active() == std::optional<ActiveEmbeddingModel>(ActiveEmbeddingModel{ "next-model", 1024 })));
	registry.activate("bge-m3", 1024);
	GN_CHECK((registry.get_active() == std::optional<ActiveEmbeddingModel>(ActiveEmbeddingModel{ "bge-m3", 1024 })));
}

GN_TEST_MAIN()
