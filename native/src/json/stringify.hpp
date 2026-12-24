// Domain: native-foundation
#pragma once
//JSON.stringify(value) / JSON.stringify(value, null, indent) と同じ綴りで書く
//  数は Number::toString、Infinity と NaN は null、key の並びは Value が持つ JS の並び
#include <string>

#include "json/value.hpp"

namespace gn::json {

std::string stringify(const Value& value);
std::string stringify(const Value& value, int indent);

}
