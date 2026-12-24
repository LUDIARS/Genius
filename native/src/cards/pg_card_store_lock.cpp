// Domain: cards-store
#include "cards/pg_card_store_lock.hpp"

#include <stdexcept>

namespace gn::cards {

void lock_card_store(pg::Session& session) {
	if (session.transaction_depth() == 0) throw std::logic_error("lock_card_store must run inside a transaction");
	//鍵は DB の中で共有される。別のスキーマの Genius と重なっても待つだけで、結果は変わらない
	(void)session.query("SELECT pg_advisory_xact_lock(hashtextextended('genius:clone_cards', 0))", {}, 1);
}

}
