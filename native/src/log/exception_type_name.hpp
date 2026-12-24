// Domain: native-foundation
#pragma once
//例外の型の名前 (TS 版の error.name に当たる)。名前は型だけで決まり、文書の内容や what() を含まないので、警告に載せてよい
#include <exception>
#include <string>
#include <typeinfo>

namespace gn::log {

//GCC / Clang は demangle、MSVC は "class " / "struct " を落とす
std::string type_name(const std::type_info& type);

//std::exception なら動的な型の名前、それ以外は "unknown"。空なら "unknown"
std::string exception_type_name(const std::exception_ptr& error);

}
