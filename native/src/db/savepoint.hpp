// Domain: persistence-schema
#pragma once
//better-sqlite3 の db.transaction(fn)() と同じ入れ子のできるトランザクション
//  外側では BEGIN (DEFERRED) と同じに、トランザクションの中では入れ子の SAVEPOINT として働く。
//  commit() しないまま破棄されたら ROLLBACK TO して RELEASE する (中で積んだ変更だけを戻す)
#include <string>

#include <lapilli/sqlite.hpp>

namespace gn::db {

class Savepoint {
public:
	explicit Savepoint(lapilli::sqlite::Database& database);
	~Savepoint();
	Savepoint(const Savepoint&) = delete;
	Savepoint& operator=(const Savepoint&) = delete;

	void commit();	//RELEASE。失敗は lapilli::sqlite::Error で、そのときは破棄で戻る

private:
	lapilli::sqlite::Database& database_;
	std::string name_;
	bool active_ = true;
};

}
