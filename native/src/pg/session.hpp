// Domain: persistence-schema
#pragma once
//プールから 1 本借りて、決まった時間の予算で文を流す道具。repository はこれを通して DB に触る
//  - 1 回の query / execute ごとに「今 + budget」を期限にする
//  - transaction は begin → 関数 → commit。例外なら rollback して投げ直す (rollback の失敗は元の例外を隠さない)。
//    入れ子にできる: 内側は SAVEPOINT → RELEASE、例外なら ROLLBACK TO で内側だけ戻す (SQLite 版の db::Savepoint と同じ使い方)
#include <chrono>
#include <cstddef>
#include <memory>
#include <type_traits>
#include <string_view>
#include <vector>

#include <portus/db.hpp>

namespace gn::pg {

class Session {
public:
	explicit Session(portus::DbPool& pool, std::chrono::milliseconds budget = std::chrono::seconds{ 30 });

	//行を返す文。max_rows を超える行が返れば std::length_error (portus::DbResult の上限)
	std::vector<portus::DbRow> query(std::string_view sql, std::vector<portus::DbText> params = {}, std::size_t max_rows = portus::db_max_rows);
	//行を返さない文 (返っても捨てずに上限で落とす)
	void execute(std::string_view sql, std::vector<portus::DbText> params = {});

	template <class Body>
	auto transaction(Body&& body) -> decltype(body()) {
		const Scope scope = open_scope();
		try {
			if constexpr (std::is_void_v<decltype(body())>) {
				body();
				close_scope(scope);
			} else {
				auto result = body();
				close_scope(scope);
				return result;
			}
		} catch (...) {
			abandon_scope(scope);
			throw;
		}
	}

	//今 transaction の中か (入れ子の深さ)
	int transaction_depth() const { return depth_; }

private:
	struct Scope {
		int depth;	//開いた後の深さ。1 なら BEGIN、2 以上なら SAVEPOINT gn_sp_<depth>
	};

	portus::DbDeadline deadline() const { return std::chrono::steady_clock::now() + budget_; }
	Scope open_scope();
	void close_scope(const Scope& scope);
	//rollback の失敗は飲み込む (接続が壊れていれば Lease が捨てる。呼び出し側は元の例外を投げ直す)
	void abandon_scope(const Scope& scope) noexcept;

	std::unique_ptr<portus::DbConnection> connection_;
	std::chrono::milliseconds budget_;
	int depth_ = 0;
};

}
