// Domain: cli-and-eval
#pragma once
//検索の評価の正解データ (JSONL) を読む (src/eval/gold-records.ts の移植)
//  1 行の形: {"query":"...","expectedSourceRefs":["reader:source#anchor"]}
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "eval/recall.hpp"

namespace gn::eval {

class GoldRecordError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

//ファイルが無ければ nullopt。形の違う行は行番号を添えて GoldRecordError、1 件も無いのも GoldRecordError
std::optional<std::vector<GoldRecord>> load_gold_records(const std::string& path);

}
