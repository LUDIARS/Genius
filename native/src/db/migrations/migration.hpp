// Domain: persistence-schema
#pragma once
//マイグレーション 1 本 (src/db/migrations/types.ts の移植)
#include <string>

#include <lapilli/sqlite.hpp>

namespace gn::db {

struct Migration {
	int version = 0;
	std::string name;
	//up が、他の表から参照される表を作り直す (SQLite の 12 手順の ALTER: 新しい表を作り、写し、古い表を消し、改名する) とき true。
	//foreign_keys = ON のままだと、子の行がある親の DROP が失敗し、RENAME が子の REFERENCES を書き換えてしまう。
	//そこで実行側がトランザクションの外で外部キー検査を止め、commit 前に foreign_key_check で確かめる。
	//PRAGMA foreign_keys はトランザクションの中では効かないので、up の中ではなくここで宣言する
	bool rebuilds_referenced_table = false;
	void (*up)(lapilli::sqlite::Database& database) = nullptr;
};

}
