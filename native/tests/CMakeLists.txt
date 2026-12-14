#1 ファイル = 1 実行ファイル = 1 ctest (名前は gn.<モジュール>.<ファイル名から _test を除いたもの>)
function(gn_add_test module name)
	set(target gn_test_${module}_${name})
	add_executable(${target} ${module}/${name}_test.cpp)
	target_link_libraries(${target} PRIVATE ${ARGN})
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
	gn_target(${target})
	add_test(NAME gn.${module}.${name} COMMAND ${target})
endfunction()

gn_add_test(db database gn_db)
gn_add_test(db migrate gn_db)
gn_add_test(portus http_smoke portus::portus)
gn_add_test(config load_config gn_config)
gn_add_test(elegantia catalog_port gn_config)
gn_add_test(commands migrate_command gn_commands)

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
