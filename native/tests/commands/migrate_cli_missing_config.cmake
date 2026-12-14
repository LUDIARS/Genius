#test/config-missing-cli.test.ts の移植: genius migrate を別プロセスで起こし、
#config が無いときに 非 0 で終わる・標準出力は空・標準エラーにコピー手順、を確かめる
#  cmake -DGENIUS=<実行ファイル> -DWORK_DIR=<作業ディレクトリ> -P migrate_cli_missing_config.cmake
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
file(WRITE "${WORK_DIR}/genius.config.example.json" "{}")
execute_process(
	COMMAND "${GENIUS}" migrate
	WORKING_DIRECTORY "${WORK_DIR}"
	RESULT_VARIABLE status
	OUTPUT_VARIABLE out
	ERROR_VARIABLE err
)
file(REMOVE_RECURSE "${WORK_DIR}")
if(status EQUAL 0)
	message(FATAL_ERROR "genius migrate exited 0 without a config\nstderr: ${err}")
endif()
if(NOT out STREQUAL "")
	message(FATAL_ERROR "genius migrate wrote to stdout without a config: ${out}")
endif()
string(FIND "${err}" "Copy genius.config.example.json to genius.config.json" found)
if(found EQUAL -1)
	message(FATAL_ERROR "stderr lacks the copy instruction: ${err}")
endif()
message(STATUS "ok   exits nonzero and prints copy instructions to stderr")
