// Domain: cards-store
#include "cards/card_group_key.hpp"

#include "text/js_string.hpp"

namespace gn::cards {

std::string card_group_key(const std::map<std::string, std::optional<std::string>>& parts) {
	//std::map はキーの昇順 (TS の Object.keys(...).sort() と同じ。キーは ASCII の項目名)
	std::string out;
	for (const auto& [name, value] : parts) {
		const std::string text = value.value_or("");
		//長さは TS と同じく UTF-16 の単位 (キーの綴りを Node 版と揃える)
		out += (out.empty() ? "" : "|") + name + ":" + std::to_string(text::utf16_length(text)) + ":" + text;
	}
	return out;
}

}
