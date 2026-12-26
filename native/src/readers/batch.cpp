// Domain: source-readers
//@spec ingest_state — 増分カーソル
#include "readers/batch.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include "readers/cursor.hpp"
#include "readers/reader_error.hpp"

namespace gn::readers {
namespace {

bool ascending(const SourceDocumentDescriptor& left, const SourceDocumentDescriptor& right) {
	return compare_cursor_positions(position_from_descriptor(left), position_from_descriptor(right)) < 0;
}

bool descending(const SourceDocumentDescriptor& left, const SourceDocumentDescriptor& right) { return ascending(right, left); }

//budget 無し = 未読を全部 (TS は Infinity で表す)
std::size_t resolve_budget(const std::string& source, std::optional<double> value) {
	if (!value) return std::numeric_limits<std::size_t>::max();
	const double budget = *value;
	if (!std::isfinite(budget) || std::trunc(budget) != budget || budget <= 0) {
		throw SourceReaderError(source, "budgetFiles must be a positive integer");
	}
	if (budget >= static_cast<double>(std::numeric_limits<std::size_t>::max())) return std::numeric_limits<std::size_t>::max();
	return static_cast<std::size_t>(budget);
}

std::vector<SourceDocumentDescriptor> take(const std::vector<SourceDocumentDescriptor>& items, std::size_t count) {
	return { items.begin(), items.begin() + static_cast<std::ptrdiff_t>(std::min(count, items.size())) };
}

template <std::predicate<CursorPosition> Predicate>
std::vector<SourceDocumentDescriptor> filter(const std::vector<SourceDocumentDescriptor>& items, Predicate predicate) {
	std::vector<SourceDocumentDescriptor> out;
	for (const auto& item : items) {
		if (predicate(position_from_descriptor(item))) out.push_back(item);
	}
	return out;
}

ReaderCursor with(const CursorPosition& high, const CursorPosition& backfill, std::optional<CatchUp> catch_up = std::nullopt) {
	ReaderCursor cursor = cursor_from_position(high);
	cursor.backfill = backfill;
	cursor.catch_up = std::move(catch_up);
	return cursor;
}

}

SourceDocumentBatch create_tier_one_batch(const std::string& source, std::vector<SourceDocumentDescriptor> descriptors,
	const std::optional<ReaderCursor>& cursor) {
	assert_cursor_for_source(source, cursor);
	std::vector<SourceDocumentDescriptor> ordered;
	for (auto& descriptor : descriptors) {
		if (!cursor || compare_cursor_positions(position_from_descriptor(descriptor), *cursor) > 0) ordered.push_back(std::move(descriptor));
	}
	std::stable_sort(ordered.begin(), ordered.end(), ascending);
	SourceDocumentBatch batch;
	batch.next_cursor = ordered.empty() ? cursor : std::optional<ReaderCursor>(cursor_from_position(position_from_descriptor(ordered.back())));
	batch.documents = std::move(ordered);
	return batch;
}

SourceDocumentBatch create_tier_two_batch(const std::string& source, std::vector<SourceDocumentDescriptor> descriptors,
	const std::optional<ReaderCursor>& cursor, std::optional<double> budget_files) {
	assert_cursor_for_source(source, cursor);
	const std::size_t budget = resolve_budget(source, budget_files);
	std::vector<SourceDocumentDescriptor> ordered = std::move(descriptors);
	std::stable_sort(ordered.begin(), ordered.end(), descending);
	if (ordered.empty()) return { {}, cursor };
	if (!cursor) {
		auto documents = take(ordered, budget);
		const auto head = position_from_descriptor(documents.front());
		const auto tail = position_from_descriptor(documents.back());
		return { std::move(documents), with(head, tail) };
	}

	std::vector<SourceDocumentDescriptor> selected;
	std::size_t remaining = budget;
	CursorPosition high = *cursor;
	CursorPosition backfill = cursor->backfill.value_or(static_cast<const CursorPosition&>(*cursor));

	if (cursor->catch_up) {
		const CatchUp active = *cursor->catch_up;
		const auto pending = filter(ordered, [&](const CursorPosition& p) {
			return compare_cursor_positions(p, high) > 0 && compare_cursor_positions(p, active.target) <= 0 &&
				compare_cursor_positions(p, active.before) < 0;
		});
		const auto taken = take(pending, remaining);
		selected.insert(selected.end(), taken.begin(), taken.end());
		remaining -= taken.size();
		if (pending.size() > taken.size()) {
			if (taken.empty()) throw SourceReaderError(source, "Tier 2 catch-up made no progress");
			return { std::move(selected), with(high, backfill, CatchUp{ active.target, position_from_descriptor(taken.back()) }) };
		}
		//追いつきの範囲を消化した。target より上に来た新しい波は次の呼び出しで始める
		//(返すバッチを常に mtime の降順に保つため。古い追いつきの後ろに新しい先頭を足さない)
		return { std::move(selected), with(active.target, backfill) };
	}

	if (remaining > 0) {
		const auto newer = filter(ordered, [&](const CursorPosition& p) { return compare_cursor_positions(p, high) > 0; });
		if (!newer.empty()) {
			const auto target = position_from_descriptor(newer.front());
			const auto taken = take(newer, remaining);
			selected.insert(selected.end(), taken.begin(), taken.end());
			remaining -= taken.size();
			if (newer.size() > taken.size()) {
				if (taken.empty()) throw SourceReaderError(source, "Tier 2 recent scan made no progress");
				return { std::move(selected), with(high, backfill, CatchUp{ target, position_from_descriptor(taken.back()) }) };
			}
			high = target;
		}
	}

	if (remaining > 0) {
		const auto older = filter(ordered, [&](const CursorPosition& p) { return compare_cursor_positions(p, backfill) < 0; });
		const auto taken = take(older, remaining);
		selected.insert(selected.end(), taken.begin(), taken.end());
		if (!taken.empty()) backfill = position_from_descriptor(taken.back());
	}
	return { std::move(selected), with(high, backfill) };
}

ReaderCursor cursor_after_part(const std::string& source, int tier, const std::vector<SourceDocumentDescriptor>& listed,
	const std::optional<ReaderCursor>& cursor, std::size_t processed) {
	if (processed == 0 || processed >= listed.size()) throw std::invalid_argument("a part of a batch is at least one document and not all of them");
	if (tier == 1) return cursor_from_position(position_from_descriptor(listed.at(processed - 1)));
	//Tier 2 は新しい順なので、初めから processed 本だけを頼んだときと同じ cursor になる
	return create_tier_two_batch(source, listed, cursor, static_cast<double>(processed)).next_cursor.value();
}

}
