// Domain: cards-store
#pragma once
//カードを足す・置き換える transaction を 1 本ずつ流す鍵 (Node 版の BEGIN IMMEDIATE に当たる)
//  同じ source_ref を 2 本の接続が同時に足す・置き換えの鎖を互い違いに張る、の両方を防ぐ。transaction の終わりで外れる。
//  表の鍵 (LOCK TABLE) にしないのは、カードの行を先に押さえる評価の transaction (CardFeedbackService) と待ち合いになるため
#include "pg/session.hpp"

namespace gn::cards {

//transaction の外で呼べば std::logic_error
void lock_card_store(pg::Session& session);

}
