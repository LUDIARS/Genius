// Domain: elegantia-route
#pragma once
//Elegantia の outbox の状態 (src/elegantia/elegantia-outbox.ts の ELEGANTIA_OUTBOX_STATES)。
//migration 012 の CHECK もここを正本にする。outbox 本体は W4 で移す
#include <array>
#include <string_view>

namespace gn::elegantia {

inline constexpr std::array<std::string_view, 5> ELEGANTIA_OUTBOX_STATES = {
	"pending-classify", "pending-send", "sent", "rejected", "skipped",
};

}
