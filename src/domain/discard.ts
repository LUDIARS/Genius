import { z } from "zod";

/**
 * Why a card or question was discarded (spec/feature/operations.md §14).
 *
 * - `ended-session`: it came from a session that Concordia confirmed as ended
 *   (`ended` / `lost` / `abandoned`) while the human's answer was still missing,
 *   so nobody will ever answer it and it must not teach the clone anything.
 *
 * Discarding is not the human's dismissal (`questions.status = 'dismissed'`)
 * nor a retirement: it is the system declining material that never carried a
 * human judgment. The DB CHECK constraints in migration 013 are built from this
 * list, so it is the single source of the vocabulary.
 */
export const DISCARD_REASONS = ["ended-session"] as const;

export const discardReasonSchema = z.enum(DISCARD_REASONS);
export type DiscardReason = z.infer<typeof discardReasonSchema>;
