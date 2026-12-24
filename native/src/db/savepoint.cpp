// Domain: persistence-schema
#include "db/savepoint.hpp"

#include <atomic>

namespace gn::db {
namespace {

//入れ子でも名前がぶつからないように連番を付ける (名前は SQL に埋め込むので値は自前の数字だけ)
std::string next_name() {
	static std::atomic<unsigned long long> counter{ 0 };
	return "gn_sp_" + std::to_string(counter.fetch_add(1));
}

}

Savepoint::Savepoint(lapilli::sqlite::Database& database) : database_(database), name_(next_name()) {
	database_.exec("SAVEPOINT " + name_);
}

Savepoint::~Savepoint() {
	if (!active_) return;
	try {
		database_.exec("ROLLBACK TO " + name_);
		database_.exec("RELEASE " + name_);
	} catch (const lapilli::sqlite::Error&) {
		//破棄では投げられない。ROLLBACK TO が失敗するのは接続が壊れたときで、そのときは外側の
		//トランザクションごと失敗として扱われる (変更は commit されない)
	}
}

void Savepoint::commit() {
	database_.exec("RELEASE " + name_);
	active_ = false;
}

}
