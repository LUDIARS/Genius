#Genius の C++ 版 (移行中)。計画は spec/plan/cpp-port.md、ビルドとテストは native/README.md
cmake_minimum_required(VERSION 3.24)
project(genius_native VERSION 0.1.0 LANGUAGES C CXX)

#Portus が C++23 を要るので揃える
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(PROJECT_IS_TOP_LEVEL)
	set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

option(GN_WARNINGS_AS_ERRORS "Treat compiler warnings in Genius sources as errors" OFF)
option(GN_BUILD_TESTS "Build the Genius C++ tests" ${PROJECT_IS_TOP_LEVEL})

#依存も含めて全部に網羅の計測と ASan・UBSan を付けるので、どのターゲットよりも先に置く
option(GN_FUZZ "Build the libFuzzer entries in fuzz/ (Clang only)" OFF)
if(GN_FUZZ)
	if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" OR MSVC)
		message(FATAL_ERROR "GN_FUZZ needs Clang (libFuzzer) for C and C++")
	endif()
	add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
	add_link_options(-fsanitize=address,undefined)
endif()

include(cmake/GnDependencies.cmake)

#Genius 自身のターゲットに付ける警告と守り。第三者のコード (gn_sqlite など) には付けない
add_library(gn_warnings INTERFACE)
if(MSVC)
	target_compile_options(gn_warnings INTERFACE /utf-8 /W4 /permissive- /external:W0)
	target_compile_definitions(gn_warnings INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
	if(GN_WARNINGS_AS_ERRORS)
		target_compile_options(gn_warnings INTERFACE /WX)
	endif()
else()
	target_compile_options(gn_warnings INTERFACE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow)
	if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		#lorica/unsafe_api.hpp が、危ない API を止めるのに Clang だけの属性 (diagnose_if) を使う。-Wpedantic はそれも知らせる
		target_compile_options(gn_warnings INTERFACE -Wno-gcc-compat)
	endif()
	if(GN_WARNINGS_AS_ERRORS)
		target_compile_options(gn_warnings INTERFACE -Werror)
	endif()
endif()

#augur_runtime: `augur contracts runtime sync` が書く生成物 (Augur の template が正本)。手で直すと sha256 がずれるので、警告が出たら template を直して写し直す
function(gn_target target)
	target_link_libraries(${target} PRIVATE gn_warnings Lorica::boundary)
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/augur_runtime)
	lorica_harden_target(${target})
	lorica_deprecate_unsafe_apis(${target})
endfunction()

#text: JS の文字列操作 (trim・UTF-16 の長さ・比較・数値の変換・JSON.stringify の綴り・UTF-8 の復号) を UTF-8 で同じ結果にする
add_library(gn_text STATIC src/text/code_points.cpp src/text/js_date.cpp src/text/js_iso_string.cpp src/text/js_number.cpp src/text/js_string.cpp src/text/js_uri.cpp src/text/utf8_decode.cpp)
target_include_directories(gn_text PUBLIC src)
gn_target(gn_text)

#json: JS の値としての JSON (key の並び・JSON.parse・JSON.stringify を Node と同じに)
add_library(gn_json STATIC src/json/parse.cpp src/json/stringify.cpp src/json/v8_parse_error.cpp src/json/value.cpp)
target_link_libraries(gn_json PUBLIC gn_text)
gn_target(gn_json)

#net: HTTP の 1 往復 (portus::fetch) の差し替え口・応答を Response#json と同じに読む・Ollama のモデル名
add_library(gn_net STATIC src/net/fetch.cpp src/net/ollama_model.cpp src/net/response_json.cpp)
target_link_libraries(gn_net PUBLIC gn_json portus::portus)
gn_target(gn_net)

#support: 時計 (Date.now) と ULID
add_library(gn_support STATIC src/clock/now_ms.cpp src/ids/ulid.cpp src/log/warning_sink.cpp src/log/exception_type_name.cpp)
target_include_directories(gn_support PUBLIC src)
target_link_libraries(gn_support PUBLIC portus::portus)
gn_target(gn_support)

#domain: カード・カテゴリの型と検証 (src/domain/ の移植)
add_library(gn_domain STATIC src/domain/card.cpp src/domain/card_schema.cpp src/domain/category_schema.cpp src/domain/distilled_card_json.cpp src/domain/outcome.cpp src/domain/outcome_proposal.cpp)
target_include_directories(gn_domain PUBLIC src)
target_link_libraries(gn_domain PUBLIC gn_json)
gn_target(gn_domain)

#db: DB を開く (src/db/database.ts の移植)・sqlite-vec の登録・マイグレーション (src/db/migrate.ts と migrations/)
file(GLOB GN_MIGRATION_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/db/migrations/*.cpp)
add_library(gn_db STATIC
	src/db/database.cpp
	src/db/sqlite_vec.cpp
	src/db/migrate.cpp
	src/db/savepoint.cpp
	${GN_MIGRATION_SOURCES}
)
target_include_directories(gn_db PUBLIC src)
target_link_libraries(gn_db PUBLIC lapilli::sqlite PRIVATE gn_sqlite)
gn_target(gn_db)

#config: genius.config.json の読み込み・検証・解決 (src/config/ の移植)。Elegantia の port は
#Excubitor catalog から読むので catalog の限定パーサ (src/elegantia/catalog-port.ts) も含める
add_library(gn_config STATIC
	src/config/allowed_origin.cpp
	src/config/config_schema.cpp
	src/config/elegantia_resolution.cpp
	src/config/environment.cpp
	src/config/environment_overrides.cpp
	src/config/http_url.cpp
	src/config/load_config.cpp
	src/config/service_version.cpp
	src/config/loopback_url.cpp
	src/config/paths.cpp
	src/config/source_resolution.cpp
	src/elegantia/catalog_port.cpp
)
target_include_directories(gn_config PUBLIC src)
target_link_libraries(gn_config PUBLIC portus::portus gn_text)
gn_target(gn_config)

#cards / categories: カードとカテゴリの読み書き (src/cards/・src/categories/ の移植)
add_library(gn_cards STATIC
	src/cards/active_card_sql.cpp
	src/cards/card_group_cache.cpp
	src/cards/card_group_key.cpp
	src/cards/card_repository.cpp
	src/cards/card_rules.cpp
	src/cards/card_revision.cpp
	src/cards/card_revision_repository.cpp
	src/cards/card_row.cpp
	src/cards/changed_card_columns.cpp
	src/cards/supersede_chain.cpp
	src/categories/category_repository.cpp
)
target_link_libraries(gn_cards PUBLIC gn_db gn_domain gn_support portus::portus)
gn_target(gn_cards)

#embedding: ベクトルの符号化・vec0・埋め込みの記憶・モデルの登録・ローカルの Ollama のクライアント・モデルの入れ替え (src/embedding/)
add_library(gn_embedding STATIC
	src/embedding/cached_embedding_client.cpp
	src/embedding/embedding_cache.cpp
	src/embedding/embedding_cache_store.cpp
	src/embedding/model_registry.cpp
	src/embedding/ollama_client.cpp
	src/embedding/reembed.cpp
	src/embedding/reembed_core.cpp
	src/embedding/vector_codec.cpp
	src/embedding/vector_store.cpp
)
target_link_libraries(gn_embedding PUBLIC gn_cards gn_config gn_net)
gn_target(gn_embedding)

#readers: 取り込み元を読むリーダ (src/readers/ の移植)
add_library(gn_readers STATIC
	src/readers/batch.cpp
	src/readers/channel_archive_reader.cpp
	src/readers/claude_jsonl_reader.cpp
	src/readers/claude_session_origin.cpp
	src/readers/codex_jsonl_reader.cpp
	src/readers/cursor.cpp
	src/readers/file_stat.cpp
	src/readers/file_tree.cpp
	src/readers/jsonl_transcript.cpp
	src/readers/line_reader.cpp
	src/readers/markdown.cpp
	src/readers/markdown_directory_reader.cpp
	src/readers/memoria_reader.cpp
	src/readers/memory_reader.cpp
	src/readers/registry.cpp
	src/readers/review_reader.cpp
	src/readers/session_log_reader.cpp
	src/readers/source_reader.cpp
	src/readers/text_file.cpp
	src/readers/tier_two_jsonl_reader.cpp
)
target_link_libraries(gn_readers PUBLIC gn_json gn_config gn_net gn_support)
gn_target(gn_readers)

#distill: 蒸留の LLM の backend (claude-cli は lapilli::process で起動、ollama は portus::fetch)・JSON の取り出しと検証
add_library(gn_distill STATIC
	src/distill/card_output_schema.cpp
	src/distill/category_vocabulary.cpp
	src/distill/claude_cli_llm.cpp
	src/distill/claude_model.cpp
	src/distill/create_distill_llm.cpp
	src/distill/distill_llm.cpp
	src/distill/distillation_service.cpp
	src/distill/json_completion.cpp
	src/distill/ollama_llm.cpp
	src/distill/output_check.cpp
	src/distill/prompt_text.cpp
	src/distill/public_card_gate.cpp
)
target_link_libraries(gn_distill PUBLIC gn_readers gn_domain gn_net gn_config gn_support Lapilli::core Lapilli::one_shot)
gn_target(gn_distill)

#classify: 判定 (src/classify/ の移植)。ローカルのテキスト LLM だけ (Jev は使わない)
add_library(gn_classify STATIC src/classify/classifier.cpp src/classify/create_classifier.cpp src/classify/text_llm_classifier.cpp)
target_include_directories(gn_classify PUBLIC src)
target_link_libraries(gn_classify PUBLIC gn_distill gn_config)
gn_target(gn_classify)
#outcome / seats / feedback / elegantia: 判断の結果・席・評価・Elegantia への写しの規則 (DB を使わない部分、W4a)
add_library(gn_outcome STATIC
	src/outcome/followup_message.cpp
	src/outcome/followup_window.cpp
	src/outcome/outcome_reply.cpp
	src/outcome/outcome_stats.cpp
	src/outcome/proposal_message.cpp
)
target_link_libraries(gn_outcome PUBLIC gn_domain)
gn_target(gn_outcome)
add_library(gn_seats STATIC src/seats/seat_decision.cpp src/seats/seat_label.cpp)
target_link_libraries(gn_seats PUBLIC gn_classify gn_domain)
gn_target(gn_seats)
add_library(gn_feedback STATIC src/feedback/archive_policy.cpp)
target_link_libraries(gn_feedback PUBLIC gn_domain)
gn_target(gn_feedback)
add_library(gn_elegantia STATIC src/elegantia/antipattern_payload.cpp src/elegantia/quality_route_eligibility.cpp)
target_link_libraries(gn_elegantia PUBLIC gn_domain)
gn_target(gn_elegantia)
#sessions: Concordia のセッションの終わりの状態・カードの元のセッション (operations.md §14)
add_library(gn_sessions STATIC src/sessions/concordia_session_status_client.cpp src/sessions/transcript_session_origins.cpp)
target_link_libraries(gn_sessions PUBLIC gn_net gn_config gn_json gn_text gn_domain)
gn_target(gn_sessions)

#ingest: 取り込みの失敗の分類・終わったセッションの末尾の未回答の判断 (W4a)、run の進め方・ログ・終わったセッションの蒸留 (W4b-3a)
add_library(gn_ingest STATIC
	src/ingest/bounded_reader_calls.cpp
	src/ingest/ended_session_distiller.cpp
	src/ingest/failure_classification.cpp
	src/ingest/ingest_options.cpp
	src/ingest/ingest_service.cpp
	src/ingest/ingest_types.cpp
	src/ingest/jsonl_ingest_logger.cpp
	src/ingest/run_notes.cpp
	src/ingest/unanswered_tail.cpp
)
target_link_libraries(gn_ingest PUBLIC gn_readers gn_embedding gn_distill gn_sessions gn_text)
gn_target(gn_ingest)

#pg: PostgreSQL (libpq で portus::DbPool を実装する)・PostgreSQL 版のスキーマとマイグレーション。
#接続先は GENIUS_DATABASE_URL (計画書 8 の 1)。PostgreSQL 16 以上と pgvector が要る
find_package(PostgreSQL REQUIRED)
add_library(gn_pg STATIC
	src/pg/connection.cpp
	src/pg/migrate.cpp
	src/pg/migrations/baseline_v13.cpp
	src/pg/migrations/migrations.cpp
	src/pg/migrations/v14_card_store.cpp
	src/pg/migrations/v15_feedback_order.cpp
	src/pg/migrations/v16_question_target_order.cpp
	src/pg/migrations/v17_ingest_failure_mtime.cpp
	src/pg/migrations/v18_outcome_proposals.cpp
	src/pg/migrations/v19_service_chains.cpp
	src/pg/pool.cpp
	src/pg/session.cpp
	src/pg/values.cpp
	src/pg/wire.cpp
)
target_include_directories(gn_pg PUBLIC src)
target_link_libraries(gn_pg PUBLIC portus::portus gn_config gn_support PostgreSQL::PostgreSQL)
if(WIN32)
	target_link_libraries(gn_pg PRIVATE ws2_32)
endif()
gn_target(gn_pg)

#pg_cards: cards・categories・revisions の repository の PostgreSQL 版 (PG-b)。規則は gn_cards と同じもの (cards/card_rules)
add_library(gn_pg_cards STATIC
	src/cards/pg_card_repository.cpp
	src/cards/pg_card_revision_repository.cpp
	src/cards/pg_card_row.cpp
	src/cards/pg_card_store_lock.cpp
	src/categories/pg_category_repository.cpp
)
target_link_libraries(gn_pg_cards PUBLIC gn_cards gn_pg)
gn_target(gn_pg_cards)

#pg_embedding: 埋め込み (ベクトルの保存と KNN・記憶・モデルの記録・入れ替え) の PostgreSQL 版 (PG-c)
add_library(gn_pg_embedding STATIC
	src/embedding/pg_embedding_cache.cpp
	src/embedding/pg_model_registry.cpp
	src/embedding/pg_reembed.cpp
	src/embedding/pg_vector_store.cpp
	src/embedding/pg_vector_text.cpp
	src/embedding/pooled_embedding_cache.cpp
)
target_link_libraries(gn_pg_embedding PUBLIC gn_embedding gn_pg_cards)
gn_target(gn_pg_embedding)

#pg_judgment: 評価・判断の結果・席の repository と service の PostgreSQL 版 (W4b-1)。SQLite 版は作らない (Node 版は W7 で消す)
add_library(gn_pg_judgment STATIC
	src/feedback/card_feedback_service.cpp
	src/feedback/pg_card_feedback_repository.cpp
	src/outcome/card_outcome_service.cpp
	src/outcome/outcome_proposal_service.cpp
	src/outcome/pg_card_outcome_repository.cpp
	src/outcome/pg_outcome_followup_repository.cpp
	src/outcome/pg_outcome_proposal_repository.cpp
	src/seats/pg_seat_repository.cpp
	src/seats/seat_proposal_service.cpp
)
target_link_libraries(gn_pg_judgment PUBLIC gn_pg_cards gn_feedback gn_outcome gn_seats)
gn_target(gn_pg_judgment)

#questions: 能動学習の質問の型・入力と LLM の出力の検証 (DB を使わない部分、W4b-2)
add_library(gn_questions STATIC
	src/questions/card_evidence.cpp
	src/questions/generated_question_schema.cpp
	src/questions/question_schema.cpp
	src/questions/question_types.cpp
	src/questions/shaped_answer_schema.cpp
)
target_link_libraries(gn_questions PUBLIC gn_distill gn_domain)
gn_target(gn_questions)

#pg_questions: 質問のキュー・gap と矛盾の検出・質問の生成・回答からのカードの PostgreSQL 版 (W4b-2)
add_library(gn_pg_questions STATIC
	src/questions/contradiction_detector.cpp
	src/questions/pg_gap_repository.cpp
	src/questions/pg_question_queue_repository.cpp
	src/questions/pg_question_repository.cpp
	src/questions/question_answer_service.cpp
	src/questions/question_generation_service.cpp
)
target_link_libraries(gn_pg_questions PUBLIC gn_questions gn_pg_cards gn_classify gn_embedding)
gn_target(gn_pg_questions)

#pg_ingest: ingest の cursor・run・失敗した文書の PostgreSQL 版と、run の後の質問の処理 (W4b-3a)
add_library(gn_pg_ingest STATIC
	src/ingest/pg_ingest_failure_store.cpp
	src/ingest/pg_ingest_run_store.cpp
	src/ingest/pg_ingest_state_store.cpp
	src/questions/ended_session_question_sweeper.cpp
	src/questions/ingest_question_hook.cpp
)
target_link_libraries(gn_pg_ingest PUBLIC gn_ingest gn_pg gn_pg_questions gn_sessions)
gn_target(gn_pg_ingest)

#elegantia_route: Elegantia への登録の outbox の口・クライアント・判定と送信 (W4b-3b、spec/feature/elegantia-route.md)
add_library(gn_elegantia_route STATIC
	src/elegantia/create_elegantia_route.cpp
	src/elegantia/elegantia_client.cpp
	src/elegantia/elegantia_outbox.cpp
	src/elegantia/quality_router.cpp
)
target_link_libraries(gn_elegantia_route PUBLIC gn_elegantia gn_classify gn_ingest gn_net gn_config gn_json gn_text)
gn_target(gn_elegantia_route)

#pg_elegantia: Elegantia への登録の outbox の PostgreSQL 版 (W4b-3b)
add_library(gn_pg_elegantia STATIC src/elegantia/pg_elegantia_outbox.cpp)
target_link_libraries(gn_pg_elegantia PUBLIC gn_elegantia_route gn_pg)
gn_target(gn_pg_elegantia)

#outcome_lifelog: 行動ログからの outcome の案 (Memoria の読み手・ローカルの絞り込みと判定、W4c)。Node 版には無い
add_library(gn_outcome_lifelog STATIC
	src/outcome/lifelog/create_outcome_proposer.cpp
	src/outcome/lifelog/evidence_filter.cpp
	src/outcome/lifelog/lifelog_event_mapping.cpp
	src/outcome/lifelog/memoria_lifelog_client.cpp
	src/outcome/lifelog/memoria_lifelog_reader.cpp
	src/outcome/lifelog/outcome_proposer.cpp
	src/outcome/lifelog/proposal_completion.cpp
)
target_link_libraries(gn_outcome_lifelog PUBLIC gn_pg_judgment gn_embedding gn_distill gn_net gn_config gn_json gn_text gn_support)
gn_target(gn_outcome_lifelog)

#relays: Concordia の genius のチャンネル (補完質問と「結果は?」の配信と返信の取り込み) と、失敗した run の通知 (W4b-3b)
add_library(gn_relays STATIC
	src/ingest/concordia_run_notifier.cpp
	src/ingest/create_run_notifier.cpp
	src/outcome/create_outcome_followup_relay.cpp
	src/outcome/outcome_followup_relay.cpp
	src/questions/concordia_chat_message.cpp
	src/questions/concordia_question_channel.cpp
	src/questions/create_question_relay.cpp
	src/questions/discord_question_relay.cpp
)
target_link_libraries(gn_relays PUBLIC gn_pg_questions gn_pg_judgment gn_ingest gn_net gn_config gn_json gn_text)
gn_target(gn_relays)

#query: 検索 (点の付け方・検索ミスの計測の記録点) と recall の評価 (DB を使わない部分、W4b-4)
add_library(gn_query STATIC src/eval/recall.cpp src/query/query_service.cpp)
target_link_libraries(gn_query PUBLIC gn_domain gn_embedding gn_support gn_text)
gn_target(gn_query)

#pg_services: カードの service・検索のベクトルの口と query_log・統計・カテゴリの埋め戻し・health・質問のキューの service の PostgreSQL 版 (W4b-4)
add_library(gn_pg_services STATIC
	src/query/create_query_log_store.cpp
	src/query/pg_query_log_store.cpp
	src/services/card_service.cpp
	src/services/categorize_backfill.cpp
	src/services/health_service.cpp
	src/services/pg_distillation_card_gateway.cpp
	src/services/pg_query_vector_port.cpp
	src/services/question_queue_service.cpp
	src/stats/pg_stats_repository.cpp
)
target_link_libraries(gn_pg_services PUBLIC gn_query gn_pg_cards gn_pg_embedding gn_pg_questions gn_distill gn_classify gn_config gn_json)
gn_target(gn_pg_services)

#input: JSON の入力の検証 (zod と同じ文面)。HTTP の経路と、Genius 自身の API のクライアントが使う
add_library(gn_input STATIC src/api/input_reader.cpp)
target_link_libraries(gn_input PUBLIC gn_json gn_text)
gn_target(gn_input)

#eval: 検索の評価の正解データ (JSONL)
add_library(gn_eval STATIC src/eval/gold_records.cpp)
target_link_libraries(gn_eval PUBLIC gn_query gn_input gn_json gn_text)
gn_target(gn_eval)

#client: Genius 自身の HTTP API のクライアント (loopback だけ)。CLI・評価・MCP が使う
add_library(gn_client STATIC
	src/client/base_url.cpp
	src/client/contracts.cpp
	src/client/genius_http_client.cpp
	src/client/local_api_request.cpp
)
target_link_libraries(gn_client PUBLIC gn_input gn_config gn_net gn_json gn_domain gn_readers)
gn_target(gn_client)

#mcp: 標準入出力の MCP サーバ (手書きの JSON-RPC、W5c)。Genius へは gn_client で繋ぐ
add_library(gn_mcp STATIC src/mcp/genius_tools.cpp src/mcp/stdio_server.cpp src/mcp/tool_definitions.cpp)
target_link_libraries(gn_mcp PUBLIC gn_client gn_input gn_domain gn_json gn_support gn_text)
gn_target(gn_mcp)

#api: HTTP の経路・入力の検証・応答の形 (通信の層に依らない部分、W5)
add_library(gn_api STATIC
	src/api/app.cpp
	src/api/dto.cpp
	src/api/http_message.cpp
	src/api/ingest_input.cpp
	src/api/query_input.cpp
	src/api/router.cpp
	src/api/routes/card_routes.cpp
	src/api/routes/category_routes.cpp
	src/api/routes/feedback_routes.cpp
	src/api/routes/health_routes.cpp
	src/api/routes/ingest_routes.cpp
	src/api/routes/outcome_proposal_routes.cpp
	src/api/routes/outcome_routes.cpp
	src/api/routes/query_routes.cpp
	src/api/routes/question_routes.cpp
	src/api/routes/seat_routes.cpp
	src/api/routes/stats_routes.cpp
)
target_link_libraries(gn_api PUBLIC gn_input gn_pg_services gn_pg_judgment gn_pg_questions gn_ingest gn_readers gn_net gn_config gn_json gn_text gn_support)
gn_target(gn_api)

#runtime: 設定から全部を組み立てる (service・ingest・後の処理・ApiApp、W5b)
add_library(gn_runtime STATIC
	src/runtime/api_backend.cpp
	src/runtime/followup_relay_wiring.cpp
	src/runtime/genius_runtime.cpp
	src/runtime/http_transport.cpp
	src/runtime/post_ingest_pipeline.cpp
	src/runtime/shutdown_resources.cpp
	src/runtime/stop_signal.cpp
)
target_link_libraries(gn_runtime PUBLIC gn_api gn_pg_services gn_pg_ingest gn_pg_elegantia gn_outcome_lifelog gn_relays gn_classify gn_distill gn_sessions)
gn_target(gn_runtime)

#wire: サービスどうしの通信の入口と、そこで受ける操作 (spec/interface/service-link.md)
add_library(gn_wire STATIC
	src/wire/chain_ledger.cpp
	src/wire/contract.cpp
	src/wire/ingest_chains.cpp
	src/wire/link_config.cpp
	src/wire/link_host.cpp
	src/wire/reads.cpp
	src/wire/service_link.cpp
	src/wire/values.cpp
)
target_link_libraries(gn_wire PUBLIC gn_api gn_config gn_ingest gn_pg Celeritas::celeritas)
gn_target(gn_wire)

#data_migration: Node 版の DB (SQLite) の中身を PostgreSQL へ移す (W6 の切り替えで 1 度だけ使う)
add_library(gn_data_migration STATIC
	src/data_migration/data_migration.cpp
	src/data_migration/row_encoding.cpp
	src/data_migration/table_specs.cpp
)
target_link_libraries(gn_data_migration PUBLIC gn_db gn_pg_embedding)
gn_target(gn_data_migration)

#commands: CLI のサブコマンド
add_library(gn_commands STATIC
	src/commands/api_commands.cpp
	src/commands/backfill_commands.cpp
	src/commands/cli.cpp
	src/commands/cli_context.cpp
	src/commands/eval_command.cpp
	src/commands/mcp_command.cpp
	src/commands/migrate_command.cpp
	src/commands/migrate_data_command.cpp
	src/commands/outcome_commands.cpp
	src/commands/parse_args.cpp
	src/commands/pg_migrate_command.cpp
	src/commands/process_io.cpp
	src/commands/seat_commands.cpp
	src/commands/serve_command.cpp
)
target_link_libraries(gn_commands PUBLIC gn_client gn_config gn_data_migration gn_db gn_eval gn_mcp gn_pg gn_runtime gn_wire)
gn_target(gn_commands)

#genius の実行ファイル
add_executable(genius src/main.cpp)
target_link_libraries(genius PRIVATE gn_commands)
gn_target(genius)
if(MSVC)
	#環境変数と path の日本語を UTF-8 で受ける (activeCodePage)
	target_sources(genius PRIVATE src/genius.manifest)
endif()
if(WIN32)
	#契約の実行時の DLL を隣に置く。無いと、起動の時点で窓を出して止まる
	add_custom_command(TARGET genius POST_BUILD COMMAND_EXPAND_LISTS
		COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:genius> $<TARGET_FILE_DIR:genius>)
endif()

if(GN_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()
if(GN_BUILD_TESTS OR GN_FUZZ)
	add_subdirectory(fuzz)
endif()
