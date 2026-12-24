// Domain: persistence-schema
#pragma once
//PostgreSQL のプールの上限と期限 (Actio の postgres_policy と同じ形)
#include <chrono>
#include <cstddef>

namespace gn::pg {

struct PoolPolicy {
	std::size_t capacity = 4;							//Genius は利用者 1 人なので少なくてよい
	std::chrono::seconds acquire_timeout{ 10 };			//プールの空き待ちと接続の合計
	std::chrono::milliseconds statement_timeout{ 60'000 };	//1 文の上限 (サーバ側の statement_timeout にも渡す)
	std::chrono::seconds keepalive_idle{ 15 };
	std::chrono::seconds idle_timeout{ 30 };			//これより長く使われていない接続は捨てて張り直す
};

}
