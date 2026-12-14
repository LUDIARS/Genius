#pragma once
//clone_cards の行 ⇔ CloneCard (src/cards/card-row.ts の移植)
//  tags は JSON の文字列配列として持つ。書くときは JSON.stringify と同じ綴りにする (Node 版と同じバイト列)
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "domain/card.hpp"

namespace gn::cards {

//SELECT に使う列 (この順で読む)
extern const std::string CLONE_CARD_COLUMNS;
//同じ列を "<alias>.<列>" にしたもの
std::string qualified_clone_card_columns(const std::string& alias);

//CLONE_CARD_COLUMNS の順で first_column から読む。tags の JSON・discard_reason が不正なら std::runtime_error
domain::CloneCard map_clone_card_row(const lapilli::sqlite::Statement& row, int first_column = 0);

//JSON.stringify(tags)
std::string encode_tags(const std::vector<std::string>& tags);

}
