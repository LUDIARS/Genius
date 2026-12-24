// Domain: native-foundation
#pragma once
//encodeURIComponent を UTF-8 の std::string で同じ結果にする
//  A-Z a-z 0-9 と - _ . ! ~ * ' ( ) 以外のバイトを %XX (16 進は大文字) にする
//  入力は正しい UTF-8 であること (json::parse・decode_utf8_lossy の結果はそう)。JS の孤立サロゲートの URIError は
//  ここでは起きない (孤立サロゲートは読んだ時点で U+FFFD になっている)
#include <string>
#include <string_view>

namespace gn::text {

std::string js_encode_uri_component(std::string_view value);
//URLSearchParams の書き出し (application/x-www-form-urlencoded): A-Z a-z 0-9 と * - . _ はそのまま、空白は "+"、ほかは %XX
std::string js_encode_form_component(std::string_view value);

}
