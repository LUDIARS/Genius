#Genius C++ の依存をそろえる。方針は spec/plan/cpp-port.md の 2 章
#  - Lorica / Portus / Lapilli / Celeritas はリポの submodule (lib/*、commit は gitlink で固定)
#  - SQLite と sqlite-vec はハッシュ固定の取得物 (Windows にはシステムの SQLite が無く、sqlite-vec はどの OS にも無い)
#    取得済みのものを使うときは -DFETCHCONTENT_SOURCE_DIR_SQLITE=<展開先> / -DFETCHCONTENT_SOURCE_DIR_SQLITE_VEC=<展開先>
include_guard(GLOBAL)
include(FetchContent)

get_filename_component(GN_LIB_DIR ${CMAKE_CURRENT_LIST_DIR}/../../lib ABSOLUTE)

function(gn_require_submodule name)
	if(NOT EXISTS ${GN_LIB_DIR}/${name}/CMakeLists.txt AND NOT EXISTS ${GN_LIB_DIR}/${name}/cpp/CMakeLists.txt)
		message(FATAL_ERROR "lib/${name} が無い。git submodule update --init lib/${name} を実行する")
	endif()
endfunction()

#--- Lorica ---------------------------------------------------------------------------------------
#固定する commit は LUDIARS の C++ 各リポと同じ (job cpp-lorica-20261111)。gitlink もこの値で、違えば止める
#(古い checkout のまま黙ってビルドしないため)。別の commit を試すときだけ -DGN_LORICA_ALLOW_OTHER_COMMIT=ON
gn_require_submodule(lorica)
set(GN_LORICA_COMMIT bf6e494bb709b9c567e1f73c40968e35553dffe1)
option(GN_LORICA_ALLOW_OTHER_COMMIT "Allow a Lorica checkout whose HEAD differs from GN_LORICA_COMMIT" OFF)
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS ${GN_LIB_DIR}/lorica/.git)
	execute_process(COMMAND ${GIT_EXECUTABLE} -C ${GN_LIB_DIR}/lorica rev-parse HEAD
		OUTPUT_VARIABLE _gn_lorica_head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _gn_lorica_rc)
	if(_gn_lorica_rc EQUAL 0 AND NOT _gn_lorica_head STREQUAL GN_LORICA_COMMIT)
		if(GN_LORICA_ALLOW_OTHER_COMMIT)
			message(WARNING "lib/lorica は ${_gn_lorica_head} (固定は ${GN_LORICA_COMMIT})")
		else()
			message(FATAL_ERROR "lib/lorica は ${_gn_lorica_head} で、固定の ${GN_LORICA_COMMIT} と違う。"
				"git submodule update --init lib/lorica を実行する")
		endif()
	endif()
endif()
set(LORICA_BUILD_PROTECTION OFF CACHE BOOL "" FORCE)
set(LORICA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
#Celeritas が契約の実行時 (Lorica::contracts、共有ライブラリ) を使う
set(LORICA_BUILD_CONTRACTS ON CACHE BOOL "" FORCE)
#Portus は find_package(Lorica CONFIG) で探す。インストールせずに submodule を使うため、
#find_package を FetchContent (取得なし、SOURCE_DIR) に向ける
FetchContent_Declare(Lorica SOURCE_DIR ${GN_LIB_DIR}/lorica OVERRIDE_FIND_PACKAGE)
FetchContent_MakeAvailable(Lorica)

#--- SQLite 3.53.4 ---------------------------------------------------------------------------------
#better-sqlite3 13.0.3 が同梱・コンパイルしている amalgamation と同一物 (Node 版と同じ実体)。Discutere と同じ取得物。
#sqlite3.c 単体の SHA256 は 6a2805f8c1ef020a7086e62258519323cf98b219e9fe87a42065d916cfebaefc
FetchContent_Declare(sqlite
	URL https://registry.npmjs.org/better-sqlite3/-/better-sqlite3-13.0.3.tgz
	URL_HASH SHA256=77e0513dc1a469fb3bceec4c7fb5ad3f403109787eda05be047ec17fd56868cb
	SOURCE_SUBDIR genius-no-build)

#--- sqlite-vec 0.1.9 -------------------------------------------------------------------------------
#npm の sqlite-vec 0.1.9 (Node 版が読み込む拡張) と同じ版の amalgamation (sqlite-vec.c 1 ファイル)
FetchContent_Declare(sqlite_vec
	URL https://github.com/asg017/sqlite-vec/releases/download/v0.1.9/sqlite-vec-0.1.9-amalgamation.tar.gz
	URL_HASH SHA256=3acd67cb4aff080c7050926fd3cf8227905fe5b7ee3829d8ee5024ab1283cf61
	SOURCE_SUBDIR genius-no-build)
FetchContent_MakeAvailable(sqlite sqlite_vec)

#SQLite は better-sqlite3 の deps/download.sh と同じコンパイル定義で静的ライブラリにする (Node 版と同じ振る舞い)。
#違いは SQLITE_OMIT_LOAD_EXTENSION を付けること: sqlite-vec は静的に登録するので、拡張の動的読み込みの口を残さない
add_library(gn_sqlite STATIC ${sqlite_SOURCE_DIR}/deps/sqlite3/sqlite3.c ${sqlite_vec_SOURCE_DIR}/sqlite-vec.c)
target_include_directories(gn_sqlite SYSTEM PUBLIC ${sqlite_SOURCE_DIR}/deps/sqlite3 ${sqlite_vec_SOURCE_DIR})
target_compile_definitions(gn_sqlite PRIVATE
	HAVE_INT16_T=1 HAVE_INT32_T=1 HAVE_INT8_T=1 HAVE_STDINT_H=1 HAVE_UINT16_T=1 HAVE_UINT32_T=1 HAVE_UINT8_T=1
	SQLITE_DEFAULT_CACHE_SIZE=-16000 SQLITE_DEFAULT_FOREIGN_KEYS=1 SQLITE_DEFAULT_MEMSTATUS=0
	SQLITE_DEFAULT_WAL_SYNCHRONOUS=1 SQLITE_DQS=0 SQLITE_ENABLE_COLUMN_METADATA SQLITE_ENABLE_DBSTAT_VTAB
	SQLITE_ENABLE_DESERIALIZE SQLITE_ENABLE_FTS3 SQLITE_ENABLE_FTS3_PARENTHESIS SQLITE_ENABLE_FTS4
	SQLITE_ENABLE_FTS5 SQLITE_ENABLE_GEOPOLY SQLITE_ENABLE_JSON1 SQLITE_ENABLE_MATH_FUNCTIONS
	SQLITE_ENABLE_PERCENTILE SQLITE_ENABLE_RTREE SQLITE_ENABLE_STAT4 SQLITE_ENABLE_UPDATE_DELETE_LIMIT
	SQLITE_LIKE_DOESNT_MATCH_BLOBS SQLITE_OMIT_DEPRECATED SQLITE_OMIT_PROGRESS_CALLBACK SQLITE_OMIT_SHARED_CACHE
	SQLITE_OMIT_TCL_VARIABLE SQLITE_SOUNDEX SQLITE_THREADSAFE=2 SQLITE_TRACE_SIZE_LIMIT=32 SQLITE_USE_URI=0
	SQLITE_OMIT_LOAD_EXTENSION)
#sqlite-vec を同じ SQLite に静的に結ぶ (sqlite3ext.h の間接呼び出しを使わない)。sqlite-vec.h を読む側も同じ定義が要る
target_compile_definitions(gn_sqlite PUBLIC SQLITE_CORE SQLITE_VEC_STATIC)
set_target_properties(gn_sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
	target_compile_options(gn_sqlite PRIVATE /w)
else()
	#第三者の C なので警告は見ない (直すのは上流)。守り (lorica_harden_target) は掛ける
	target_compile_options(gn_sqlite PRIVATE -w)
	target_link_libraries(gn_sqlite PUBLIC ${CMAKE_DL_LIBS} m)
endif()
find_package(Threads REQUIRED)
target_link_libraries(gn_sqlite PUBLIC Threads::Threads)
lorica_harden_target(gn_sqlite)
add_library(SQLite::SQLite3 ALIAS gn_sqlite)

#--- Lapilli cpp/sqlite (prepared statement と bind だけの薄いラッパー) --------------------------------
#lapilli は find_package(SQLite3) でシステムの SQLite を探す。上の gn_sqlite を使わせるため、
#find_package を空の FetchContent に向ける (ターゲット SQLite::SQLite3 はすでにある)
gn_require_submodule(lapilli)
file(WRITE ${CMAKE_BINARY_DIR}/_gn_sqlite3_pkg/CMakeLists.txt
	"# SQLite3 は GnDependencies.cmake の gn_sqlite (SQLite::SQLite3) を使う。ここでは何もしない\n")
FetchContent_Declare(SQLite3 SOURCE_DIR ${CMAKE_BINARY_DIR}/_gn_sqlite3_pkg OVERRIDE_FIND_PACKAGE)
FetchContent_MakeAvailable(SQLite3)
set(LAPILLI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LAPILLI_LORICA_DIR ${GN_LIB_DIR}/lorica CACHE PATH "" FORCE)
add_subdirectory(${GN_LIB_DIR}/lapilli/cpp/sqlite ${CMAKE_BINARY_DIR}/_lapilli_sqlite EXCLUDE_FROM_ALL)

#--- Portus (HTTP サーバ / ルータ・HTTP(S) クライアント・ログ・JSON) ----------------------------------
gn_require_submodule(portus)
find_package(OpenSSL 3.0 REQUIRED)
set(PORTUS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PORTUS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(${GN_LIB_DIR}/portus/cpp ${CMAKE_BINARY_DIR}/_portus EXCLUDE_FROM_ALL)

#--- Lapilli native (子プロセスの起動・claude -p の起動の境界) ------------------------------------------
#distill の claude-cli backend が使う。lapilli::process (シェルを通さない起動・時間切れ・出力の上限・プロセス木ごと止める) と
#lapilli::one_shot::resolve_model (Node 版の @ludiars/one-shot の resolveModel と同じ)。
#OpenSSL / Boost を使う crypto と net は要らないので作らない。nlohmann_json は Lapilli がハッシュ固定で取る (許可表の依存)
set(LAPILLI_NATIVE_CRYPTO OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_NET OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_ONE_SHOT ON CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${GN_LIB_DIR}/lapilli/native ${CMAKE_BINARY_DIR}/_lapilli_native EXCLUDE_FROM_ALL)

#--- Celeritas (サービスどうしの通信) ------------------------------------------------------------------
#wire が使う。同じ PC の相手とは管 (名前付きパイプか AF_UNIX)、別の PC の相手とは wss。上の Lorica と Portus をそのまま使う
gn_require_submodule(celeritas)
set(CELERITAS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CELERITAS_BUILD_BENCH OFF CACHE BOOL "" FORCE)
add_subdirectory(${GN_LIB_DIR}/celeritas ${CMAKE_BINARY_DIR}/_celeritas EXCLUDE_FROM_ALL)
#見出しは Celeritas 自身の警告の決まりで書かれている。こちらの、より厳しい警告 (GCC の -Wshadow) を当てない
set_property(TARGET celeritas PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
	"$<TARGET_PROPERTY:celeritas,INTERFACE_INCLUDE_DIRECTORIES>")
