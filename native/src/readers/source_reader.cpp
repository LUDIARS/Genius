// Domain: source-readers
#include "readers/source_reader.hpp"

#include <algorithm>

namespace gn::readers {

bool is_source_name(std::string_view value) {
	return std::find(SOURCE_NAMES.begin(), SOURCE_NAMES.end(), value) != SOURCE_NAMES.end();
}

std::string source_ref_for(const SourceDocumentDescriptor& descriptor) { return descriptor.source + ":" + descriptor.locator; }

}
