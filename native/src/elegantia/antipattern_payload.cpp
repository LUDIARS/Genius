// Domain: elegantia-route
//@implements SPEC-GENIUS-ELEGANTIA-ROUTE
#include "elegantia/antipattern_payload.hpp"

#include <cstddef>

#include "text/code_points.hpp"
#include "text/js_string.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:d149101f */
#include "../contracts/antipattern_payload.contract.hpp" /* augur-inject:contract-predicate:f2126cb0 */

namespace gn::elegantia {
namespace {

//Elegantia の title の上限に依らず一覧で読める長さ (符号点の数)
constexpr std::size_t MAX_TITLE_LENGTH = 120;

//text.split(/\r?\n/, 1)[0].trim() (\r は trim が落とすので \n で切るだけでよい)
std::string first_line(std::string_view text) {
	return text::js_trim(text.substr(0, text.find('\n')));
}

//[...text] (符号点) で max を超えたら max - 1 文字 + …
std::string truncate(const std::string& text, std::size_t max) {
	std::size_t count = 0;
	std::size_t cut = 0;
	std::size_t i = 0;
	while (i < text.size()) {
		if (count == max - 1) cut = i;
		i += text::next_code_point(text, i).length;
		++count;
	}
	return count <= max ? text : text.substr(0, cut) + "…";
}

json::Value string_array(const std::vector<std::string>& items) {
	json::Value::Array array;
	for (const std::string& item : items) array.emplace_back(item);
	return json::Value(std::move(array));
}

}

std::string elegantia_source_ref(std::string_view card_id) {
	return "genius:card:" + std::string(card_id);
}

ElegantiaAntipatternInput to_elegantia_antipattern(const domain::CloneCard& card) { return ::augur::invoke_observed(::augur::ContractSpec{"C-9", "b38a7356", "src/elegantia/antipattern_payload.cpp:46"}, contracts::to_elegantia_antipattern_checks, [&]() -> ElegantiaAntipatternInput { /* augur-inject:contract-wrap:b38a7356 */
	return {
		elegantia_source_ref(card.id),
		truncate(first_line(card.judgment), MAX_TITLE_LENGTH),
		card.rationale,
		{ card.situation },
		card.judgment,
		card.tags,
	};
}, card); /* augur-inject:contract-end:b38a7356 */ }

json::Value antipattern_payload_json(const ElegantiaAntipatternInput& input) {
	json::Value body = json::Value::object();
	body.set("sourceRef", input.source_ref);
	body.set("title", input.title);
	body.set("summary", input.summary);
	body.set("detect", string_array(input.detect));
	body.set("fix", input.fix);
	body.set("tags", string_array(input.tags));
	body.set("augur", json::Value());
	return body;
}

}
