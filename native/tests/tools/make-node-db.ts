// Node 版 (better-sqlite3 + npm の sqlite-vec) で Genius の DB を作る。C++ 版がそれをそのまま開けることを
// native/tests/db/node_compat_test.cpp が確かめる (ctest の gn.db.node_compat が先にこれを動かす)。
//   npx tsx native/tests/tools/make-node-db.ts <出力先の .db>
// 合成データだけを書く (実データは使わない)。
import { rmSync } from "node:fs";
import { openDatabase, runMigrations } from "../../../src/db/index.js";

const target = process.argv[2];
if (target === undefined) {
  throw new Error("usage: make-node-db.ts <output.db>");
}
for (const suffix of ["", "-wal", "-shm"]) rmSync(`${target}${suffix}`, { force: true });

function unit2(x: number, y: number): Buffer {
  const vector = new Float32Array(1024);
  vector[0] = x;
  vector[1] = y;
  return Buffer.from(vector.buffer);
}

const database = openDatabase(target);
try {
  runMigrations(database);
  const insert = database.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)");
  insert.run("node-a", unit2(1, 0));
  insert.run("node-b", unit2(0, 1));
  insert.run("node-c", unit2(0.9, 0.1));
  // C++ 側が WAL のまま読めることも確かめたいので checkpoint はしない
} finally {
  database.close();
}
