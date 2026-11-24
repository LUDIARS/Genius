import type { GeniusDatabase } from "../database.js";

export interface Migration {
  version: number;
  name: string;
  /**
   * `true` when `up` rebuilds a table that other tables reference
   * (SQLite's documented 12-step ALTER: create the new table, copy, drop the
   * old one, rename). With `foreign_keys = ON` the DROP fails on existing child
   * rows and a RENAME rewrites the children's REFERENCES, so the runner turns
   * enforcement off around the transaction and runs `foreign_key_check` before
   * commit. `PRAGMA foreign_keys` is a no-op inside a transaction, which is why
   * this has to be declared instead of done inside `up`.
   */
  rebuildsReferencedTable?: boolean;
  up(database: GeniusDatabase): void;
}
