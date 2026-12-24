// Domain: elegantia-route
#include "elegantia/elegantia_outbox.hpp"

namespace gn::elegantia {

std::string_view outbox_stage_name(ElegantiaOutboxStage stage) { return stage == ElegantiaOutboxStage::classify ? "classify" : "send"; }

}
