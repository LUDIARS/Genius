// Domain: cards-store
#pragma once
//PostgreSQL の clone_cards の行 ⇔ CloneCard (cards/card_row の SQLite 版と同じ列の順・同じ検査)
#include <cstddef>

#include <portus/db.hpp>

#include "domain/card.hpp"

namespace gn::cards {

//CLONE_CARD_COLUMNS の順で first_column から読む。値が読めなければ std::runtime_error
domain::CloneCard map_pg_clone_card_row(const portus::DbRow& row, std::size_t first_column = 0);

}
