// Domain: http-api
#pragma once
//取り込みの入力の検査。HTTP の口とサービス間の口が同じものを使う
#include "ingest/ingest_types.hpp"
#include "json/value.hpp"

namespace gn::api {

//誤りがあれば ApiInputError
ingest::IngestOptions read_ingest_options(const json::Value& body);

}
