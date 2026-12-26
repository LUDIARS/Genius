#Windows には rpath が無いので、契約の実行時の DLL を試験の実行ファイルの隣に置く (試験ごとに写すと、並べた組み立てがぶつかる)
if(WIN32)
	add_custom_target(gn_test_runtime_dlls
		COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:Lorica::contracts> ${CMAKE_CURRENT_BINARY_DIR})
endif()

#1 ファイル = 1 実行ファイル = 1 ctest (名前は gn.<モジュール>.<ファイル名から _test を除いたもの>)
function(gn_add_test module name)
	set(target gn_test_${module}_${name})
	add_executable(${target} ${module}/${name}_test.cpp)
	target_link_libraries(${target} PRIVATE ${ARGN})
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
	gn_target(${target})
	if(MSVC)
		target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)	#テストは std::getenv を使う (1 スレッドのうちに読む)
	endif()
	add_test(NAME gn.${module}.${name} COMMAND ${target})
	if(TARGET gn_test_runtime_dlls)
		add_dependencies(${target} gn_test_runtime_dlls)
	endif()
endfunction()

gn_add_test(db database gn_db)
gn_add_test(db migrate gn_db)
gn_add_test(portus http_smoke portus::portus)
gn_add_test(config load_config gn_config)
gn_add_test(elegantia catalog_port gn_config)
gn_add_test(commands migrate_command gn_commands)
gn_add_test(text js_string gn_text)
gn_add_test(text json_text gn_json)
gn_add_test(domain card_schema gn_domain)
gn_add_test(cards card_repository gn_cards)
gn_add_test(cards card_group_cache gn_cards)
gn_add_test(cards supersede_chain gn_cards)
gn_add_test(cards card_revision_repository gn_cards)
gn_add_test(categories category_repository gn_cards)
gn_add_test(embedding vector_store gn_embedding)
gn_add_test(embedding embedding_cache gn_embedding)
gn_add_test(embedding model_registry gn_embedding)
gn_add_test(embedding ollama_client gn_embedding)
gn_add_test(embedding reembed gn_embedding)
gn_add_test(distill json_completion gn_distill)
gn_add_test(distill backend_readiness gn_distill)
gn_add_test(distill distillation_service gn_distill)
gn_add_test(distill public_card_gate_security gn_distill)
gn_add_test(distill prompt_calibration gn_distill)
gn_add_test(classify text_llm_classifier gn_classify)
gn_add_test(ingest failure_classification gn_ingest)
gn_add_test(ingest ended_session_discard gn_ingest)
gn_add_test(ingest ingest_contracts gn_ingest)
gn_add_test(ingest jsonl_ingest_logger gn_ingest)
gn_add_test(ingest ended_session_distiller gn_ingest)
gn_add_test(sessions session_origins gn_sessions)
gn_add_test(questions ingest_question_hook gn_pg_ingest)
gn_add_test(elegantia antipattern_payload gn_elegantia)
gn_add_test(elegantia elegantia_client gn_elegantia_route)
gn_add_test(ingest concordia_run_notifier gn_relays)
gn_add_test(ingest relay_factories gn_relays gn_elegantia_route)
gn_add_test(questions discord_relay gn_relays)
gn_add_test(outcome outcome_record gn_outcome)
gn_add_test(outcome outcome_followup gn_outcome)
gn_add_test(outcome lifelog_reader gn_outcome_lifelog)
gn_add_test(outcome seat_proposal gn_seats)
gn_add_test(feedback card_feedback gn_feedback)
gn_add_test(questions question_types gn_questions)
gn_add_test(eval recall gn_query)
target_compile_definitions(gn_test_distill_prompt_calibration PRIVATE GN_DISTILL_PROMPT="${CMAKE_CURRENT_SOURCE_DIR}/../../prompts/distill.md")
#偽の claude CLI (test/fixtures/fake-claude.mjs と同じ振る舞い)
add_executable(gn_fake_claude distill/fake_claude.cpp)
target_link_libraries(gn_fake_claude PRIVATE gn_json)
gn_target(gn_fake_claude)
target_compile_definitions(gn_test_distill_backend_readiness PRIVATE GN_FAKE_CLAUDE="$<TARGET_FILE:gn_fake_claude>")
add_dependencies(gn_test_distill_backend_readiness gn_fake_claude)
gn_add_test(readers markdown_readers gn_readers)
gn_add_test(readers review_reader gn_readers)
gn_add_test(readers registry_cursor gn_readers)
gn_add_test(readers jsonl_readers gn_readers)
gn_add_test(readers memoria_reader gn_readers)
foreach(_gn_reader_test markdown_readers review_reader jsonl_readers registry_cursor)
	target_compile_definitions(gn_test_readers_${_gn_reader_test} PRIVATE GN_READER_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../../test/fixtures/readers")
endforeach()

#genius migrate を別プロセスで起こす (test/config-missing-cli.test.ts の移植)
add_test(NAME gn.commands.migrate_cli_missing_config
	COMMAND ${CMAKE_COMMAND} -DGENIUS=$<TARGET_FILE:genius> -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/migrate-cli-missing-config
		-P ${CMAKE_CURRENT_SOURCE_DIR}/commands/migrate_cli_missing_config.cmake)

#--- Node 版との互換 (Node 版が作った DB を C++ 版が開く) ---------------------------------------------
#リポのルートで npm ci 済みなら既定で作る。作らないときは configure がそう言う (黙って抜かない)。
#CI は -DGN_NODE_COMPAT_TESTS=ON を渡し、npm が無ければ configure を失敗させる
get_filename_component(GN_REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
if(WIN32)
	set(_gn_tsx ${GN_REPO_ROOT}/node_modules/.bin/tsx.cmd)
else()
	set(_gn_tsx ${GN_REPO_ROOT}/node_modules/.bin/tsx)
endif()
if(EXISTS ${_gn_tsx})
	set(_gn_node_compat_default ON)
else()
	set(_gn_node_compat_default OFF)
endif()
option(GN_NODE_COMPAT_TESTS "Build the tests that open a database written by the Node build (needs npm ci at the repo root)" ${_gn_node_compat_default})
if(GN_NODE_COMPAT_TESTS)
	if(NOT EXISTS ${_gn_tsx})
		message(FATAL_ERROR "GN_NODE_COMPAT_TESTS=ON だが ${_gn_tsx} が無い。リポのルートで npm ci --include=dev を実行する")
	endif()
	set(_gn_node_db ${CMAKE_CURRENT_BINARY_DIR}/node-compat/genius.db)
	set(_gn_node_db_v8 ${CMAKE_CURRENT_BINARY_DIR}/node-compat/genius-v8.db)
	file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/node-compat)
	add_test(NAME gn.db.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/make-node-db.ts ${_gn_node_db}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	add_test(NAME gn.db.node_compat.setup_v8
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/make-node-db.ts ${_gn_node_db_v8} --through 8
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.db.node_compat.setup gn.db.node_compat.setup_v8 PROPERTIES FIXTURES_SETUP gn_node_db)
	gn_add_test(db node_compat gn_db)
	set_tests_properties(gn.db.node_compat PROPERTIES FIXTURES_REQUIRED gn_node_db
		ENVIRONMENT "GN_NODE_DB=${_gn_node_db};GN_NODE_DB_V8=${_gn_node_db_v8}")

	#カード・ベクトル・埋め込みキャッシュ: Node 版が書いたものを C++ 版が読み (gn.cards.node_compat)、
	#同じ入力から C++ 版が書いた行を Node 版の行と比べる (gn.cards.node_compat.compare)
	set(_gn_cards_fixture ${CMAKE_CURRENT_SOURCE_DIR}/cards/node_compat_cards.json)
	set(_gn_node_cards_db ${CMAKE_CURRENT_BINARY_DIR}/node-compat/cards-node.db)
	set(_gn_cpp_cards_db ${CMAKE_CURRENT_BINARY_DIR}/node-compat/cards-cpp.db)
	add_test(NAME gn.cards.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/card-roundtrip.ts write ${_gn_node_cards_db} ${_gn_cards_fixture}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.cards.node_compat.setup PROPERTIES FIXTURES_SETUP gn_node_cards)
	gn_add_test(cards node_compat gn_embedding)
	set_tests_properties(gn.cards.node_compat PROPERTIES FIXTURES_REQUIRED gn_node_cards FIXTURES_SETUP gn_cpp_cards
		ENVIRONMENT "GN_CARDS_FIXTURE=${_gn_cards_fixture};GN_NODE_CARDS_DB=${_gn_node_cards_db};GN_CPP_CARDS_DB=${_gn_cpp_cards_db}")
	add_test(NAME gn.cards.node_compat.compare
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/card-roundtrip.ts compare ${_gn_node_cards_db} ${_gn_cpp_cards_db}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.cards.node_compat.compare PROPERTIES FIXTURES_REQUIRED "gn_node_cards;gn_cpp_cards")

	#JS の数値・JSON・日時の扱い (Number・String・JSON.parse・JSON.stringify・Date.parse) の突き合わせ。
	#日時はローカル時刻を含むので、夏時間の無い東京と夏時間のあるニューヨークの 2 つの TZ で動かす
	add_executable(gn_test_text_js_compat text/js_compat_test.cpp)
	target_link_libraries(gn_test_text_js_compat PRIVATE gn_json)
	target_include_directories(gn_test_text_js_compat PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
	gn_target(gn_test_text_js_compat)
	foreach(_gn_tz_pair "tokyo|Asia/Tokyo" "new_york|America/New_York")
		string(REPLACE "|" ";" _gn_tz_parts "${_gn_tz_pair}")
		list(GET _gn_tz_parts 0 _gn_tz_name)
		list(GET _gn_tz_parts 1 _gn_tz)
		set(_gn_js_compat_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/js-compat-${_gn_tz_name}.json)
		add_test(NAME gn.text.js_compat.setup_${_gn_tz_name}
			COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/js-compat.ts ${_gn_js_compat_json}
			WORKING_DIRECTORY ${GN_REPO_ROOT})
		set_tests_properties(gn.text.js_compat.setup_${_gn_tz_name} PROPERTIES FIXTURES_SETUP gn_js_compat_${_gn_tz_name}
			ENVIRONMENT "TZ=${_gn_tz}")
		add_test(NAME gn.text.js_compat.${_gn_tz_name} COMMAND gn_test_text_js_compat)
		set_tests_properties(gn.text.js_compat.${_gn_tz_name} PROPERTIES FIXTURES_REQUIRED gn_js_compat_${_gn_tz_name}
			ENVIRONMENT "TZ=${_gn_tz};GN_JS_COMPAT_JSON=${_gn_js_compat_json}")
	endforeach()

	#リーダ: 癖のあるファイルのディレクトリと Memoria の応答を Node 版と C++ 版で読み、結果を綴りまで比べる。
	#Memoria の時差の無い時刻はローカル時刻なので、夏時間のあるニューヨークに決めて動かす
	set(_gn_reader_compat_dir ${CMAKE_CURRENT_BINARY_DIR}/node-compat/readers)
	set(_gn_reader_compat_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/readers.json)
	add_test(NAME gn.readers.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/reader-compat.ts ${_gn_reader_compat_dir} ${_gn_reader_compat_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.readers.node_compat.setup PROPERTIES FIXTURES_SETUP gn_reader_compat
		ENVIRONMENT "TZ=America/New_York")
	gn_add_test(readers node_compat gn_readers)
	set_tests_properties(gn.readers.node_compat PROPERTIES FIXTURES_REQUIRED gn_reader_compat
		ENVIRONMENT "TZ=America/New_York;GN_READER_COMPAT_DIR=${_gn_reader_compat_dir};GN_READER_COMPAT_JSON=${_gn_reader_compat_json}")

	#json-completion: LLM の出力の並びを Node 版と C++ 版に渡し、取り出せた値・失敗の文面・頼み直しの指示を比べる
	set(_gn_json_completion_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/json-completion.json)
	add_test(NAME gn.distill.json_completion_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/json-completion-compat.ts ${_gn_json_completion_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.distill.json_completion_compat.setup PROPERTIES FIXTURES_SETUP gn_json_completion_compat)
	gn_add_test(distill json_completion_compat gn_distill)
	set_tests_properties(gn.distill.json_completion_compat PROPERTIES FIXTURES_REQUIRED gn_json_completion_compat
		ENVIRONMENT "GN_JSON_COMPLETION_COMPAT_JSON=${_gn_json_completion_json}")

	#DistillationService: 用途ごとの LLM の出力を Node 版と C++ 版に渡し、依頼・保存・置き換え・警告・結果を比べる
	set(_gn_distillation_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/distillation.json)
	add_test(NAME gn.distill.distillation_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/distillation-compat.ts ${_gn_distillation_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.distill.distillation_compat.setup PROPERTIES FIXTURES_SETUP gn_distillation_compat)
	gn_add_test(distill distillation_compat gn_distill)
	set_tests_properties(gn.distill.distillation_compat PROPERTIES FIXTURES_REQUIRED gn_distillation_compat
		ENVIRONMENT "GN_DISTILLATION_COMPAT_JSON=${_gn_distillation_json}")

	#TextLlmClassifier: 判定の LLM の出力を Node 版と C++ 版に渡し、依頼と判定・失敗の文面を比べる
	set(_gn_classify_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/classify.json)
	add_test(NAME gn.classify.classify_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/classify-compat.ts ${_gn_classify_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.classify.classify_compat.setup PROPERTIES FIXTURES_SETUP gn_classify_compat)
	gn_add_test(classify classify_compat gn_classify)
	set_tests_properties(gn.classify.classify_compat PROPERTIES FIXTURES_REQUIRED gn_classify_compat
		ENVIRONMENT "GN_CLASSIFY_COMPAT_JSON=${_gn_classify_json}")

	#W4a の判断の規則: 癖のある入力を Node 版と C++ 版に渡し、結果か失敗の文面を綴りまで比べる
	set(_gn_judgment_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/judgment.json)
	add_test(NAME gn.outcome.judgment_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/judgment-compat.ts ${_gn_judgment_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.outcome.judgment_compat.setup PROPERTIES FIXTURES_SETUP gn_judgment_compat)
	gn_add_test(outcome judgment_compat gn_outcome gn_seats gn_feedback gn_elegantia gn_ingest)
	set_tests_properties(gn.outcome.judgment_compat PROPERTIES FIXTURES_REQUIRED gn_judgment_compat
		ENVIRONMENT "GN_JUDGMENT_COMPAT_JSON=${_gn_judgment_json}")

	#カードの service・検索・重複の検出・統計・書き出し: 同じ手順を Node 版 (SQLite) と C++ 版 (PostgreSQL) で動かして比べる
	set(_gn_services_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/services.json)
	set(_gn_migration_db ${CMAKE_CURRENT_BINARY_DIR}/node-compat/data-migration.db)
	add_test(NAME gn.services.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/services-compat.ts ${_gn_services_json} ${_gn_migration_db}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.services.node_compat.setup PROPERTIES FIXTURES_SETUP gn_services_compat)
	gn_add_test(services node_compat gn_pg_services)
	set_tests_properties(gn.services.node_compat PROPERTIES FIXTURES_REQUIRED gn_services_compat
		SKIP_RETURN_CODE 77 RESOURCE_LOCK gn_postgres ENVIRONMENT "GN_SERVICES_COMPAT_JSON=${_gn_services_json}")

	#データの移行 (W6): 上の手順を終えた Node 版の DB に残りの表の行を足し、genius migrate-data で移した先が同じ答えを返すか
	set(_gn_migration_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/data-migration.json)
	add_test(NAME gn.data_migration.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/data-migration-compat.ts ${_gn_migration_db} ${_gn_migration_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.data_migration.node_compat.setup PROPERTIES FIXTURES_REQUIRED gn_services_compat FIXTURES_SETUP gn_data_migration_compat)
	gn_add_test(data_migration node_compat gn_api gn_commands gn_pg_services)
	set_tests_properties(gn.data_migration.node_compat PROPERTIES FIXTURES_REQUIRED "gn_services_compat;gn_data_migration_compat"
		SKIP_RETURN_CODE 77 RESOURCE_LOCK gn_postgres
		ENVIRONMENT "GN_SERVICES_COMPAT_JSON=${_gn_services_json};GN_DATA_MIGRATION_DB=${_gn_migration_db};GN_DATA_MIGRATION_JSON=${_gn_migration_json}")

	#HTTP の経路の突き合わせ (偽の services の上。DB は使わない)
	set(_gn_api_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/api.json)
	add_test(NAME gn.api.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/api-compat.ts ${_gn_api_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.api.node_compat.setup PROPERTIES FIXTURES_SETUP gn_api_compat)
	gn_add_test(api node_compat gn_api)
	set_tests_properties(gn.api.node_compat PROPERTIES FIXTURES_REQUIRED gn_api_compat
		ENVIRONMENT "GN_API_COMPAT_JSON=${_gn_api_json}")

	#CLI と、Genius 自身の API のクライアントの突き合わせ (決まった応答を返す fetch の上。DB は使わない)
	set(_gn_cli_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/cli.json)
	add_test(NAME gn.commands.cli_node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/cli-compat.ts ${_gn_cli_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.commands.cli_node_compat.setup PROPERTIES FIXTURES_SETUP gn_cli_compat)
	gn_add_test(commands cli_node_compat gn_commands)
	set_tests_properties(gn.commands.cli_node_compat PROPERTIES FIXTURES_REQUIRED gn_cli_compat
		ENVIRONMENT "GN_CLI_COMPAT_JSON=${_gn_cli_json}")

	#MCP の突き合わせ (本物の SDK のサーバに同じ行を渡す。DB は使わない)
	set(_gn_mcp_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/mcp.json)
	add_test(NAME gn.mcp.node_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/mcp-compat.ts ${_gn_mcp_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.mcp.node_compat.setup PROPERTIES FIXTURES_SETUP gn_mcp_compat)
	gn_add_test(mcp node_compat gn_commands)
	set_tests_properties(gn.mcp.node_compat PROPERTIES FIXTURES_REQUIRED gn_mcp_compat
		ENVIRONMENT "GN_MCP_COMPAT_JSON=${_gn_mcp_json}")

	#URL 検査の突き合わせ (Node 版の WHATWG URL と C++ 版)
	set(_gn_url_cases_json ${CMAKE_CURRENT_BINARY_DIR}/node-compat/url-cases.json)
	add_test(NAME gn.config.url_compat.setup
		COMMAND ${_gn_tsx} ${CMAKE_CURRENT_SOURCE_DIR}/tools/url-cases.ts ${CMAKE_CURRENT_SOURCE_DIR}/config/url_cases.txt ${_gn_url_cases_json}
		WORKING_DIRECTORY ${GN_REPO_ROOT})
	set_tests_properties(gn.config.url_compat.setup PROPERTIES FIXTURES_SETUP gn_url_cases)
	gn_add_test(config url_compat gn_config)
	set_tests_properties(gn.config.url_compat PROPERTIES FIXTURES_REQUIRED gn_url_cases
		ENVIRONMENT "GN_URL_CASES_JSON=${_gn_url_cases_json}")
else()
	message(STATUS "Genius: Node 版との互換テスト (gn.db.node_compat・gn.config.url_compat) は作らない。リポのルートで npm ci --include=dev すると作る")
endif()

gn_add_test(api app gn_api)
gn_add_test(client client_http gn_client)
gn_add_test(mcp mcp_smoke gn_commands)
gn_add_test(commands eval_command gn_commands)

#PostgreSQL に繋ぐテスト。GN_TEST_DATABASE_URL が無ければ 77 で「飛ばした」になる (tests/pg_test_database.hpp)
function(gn_add_pg_test module name)
	gn_add_test(${module} ${name} ${ARGN})
	set_tests_properties(gn.${module}.${name} PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK gn_postgres)
endfunction()

gn_add_test(pg pool_config gn_pg)
gn_add_pg_test(pg pool gn_pg)
gn_add_pg_test(pg migrate gn_pg)
gn_add_pg_test(pg pg_many_ids gn_pg_judgment)
gn_add_pg_test(commands pg_migrate_command gn_commands)
gn_add_pg_test(cards pg_card_repository gn_pg_cards)
gn_add_pg_test(cards pg_card_revision_repository gn_pg_cards)
gn_add_pg_test(categories pg_category_repository gn_pg_cards)
gn_add_pg_test(embedding pg_vector_store gn_pg_embedding)
gn_add_pg_test(embedding pg_embedding_cache gn_pg_embedding)
gn_add_pg_test(embedding pg_model_registry gn_pg_embedding)
gn_add_pg_test(embedding pg_reembed gn_pg_embedding)
gn_add_pg_test(feedback pg_card_feedback gn_pg_judgment)
gn_add_pg_test(outcome pg_outcome_record gn_pg_judgment)
gn_add_pg_test(outcome pg_outcome_followup gn_pg_judgment)
gn_add_pg_test(outcome pg_outcome_proposal gn_outcome_lifelog)
gn_add_pg_test(outcome pg_seat_proposal gn_pg_judgment)
gn_add_pg_test(questions pg_question_queue gn_pg_questions)
gn_add_pg_test(questions pg_active_questioning gn_pg_questions)
gn_add_pg_test(questions pg_ended_session_questions gn_pg_ingest)
gn_add_pg_test(ingest pg_ingest_stores gn_pg_ingest)
gn_add_pg_test(ingest pg_ingest_service gn_pg_ingest)
gn_add_pg_test(ingest pg_ingest_failure_isolation gn_pg_ingest)
gn_add_pg_test(elegantia pg_quality_router gn_pg_elegantia gn_pg_cards)
gn_add_pg_test(outcome pg_outcome_followup_relay gn_relays gn_pg_ingest)
gn_add_pg_test(services pg_card_discard gn_pg_services gn_pg_judgment gn_elegantia)
gn_add_pg_test(services pg_card_retirement gn_pg_services)
gn_add_pg_test(services pg_card_service_atomicity gn_pg_services gn_pg_judgment)
gn_add_pg_test(services pg_categorize_backfill gn_pg_services)
gn_add_pg_test(services pg_queue_and_health gn_pg_services)
gn_add_pg_test(query pg_query_log gn_pg_services)
gn_add_pg_test(query pg_query_performance gn_pg_services)
gn_add_pg_test(ingest pg_ended_session_discard gn_pg_services gn_pg_ingest)
gn_add_pg_test(ingest pg_ingest_idempotency gn_pg_services gn_pg_ingest)

gn_add_test(runtime shutdown_resources gn_runtime)
gn_add_test(runtime http_transport gn_runtime)
gn_add_pg_test(runtime pg_clone_api gn_runtime)
gn_add_pg_test(runtime pg_genius_runtime gn_runtime)
gn_add_pg_test(commands pg_serve_command gn_commands)
gn_add_pg_test(commands pg_cli gn_commands)
gn_add_test(data_migration row_encoding gn_data_migration)
gn_add_pg_test(data_migration pg_data_migration gn_commands)

gn_add_test(wire link_config gn_wire)
gn_add_test(wire service_link gn_wire)
gn_add_pg_test(wire pg_ingest_chain gn_wire gn_pg_ingest)
