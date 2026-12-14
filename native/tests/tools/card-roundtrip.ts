// カード・ベクトル・埋め込みキャッシュの Node 版と C++ 版の互換 (spec/plan/cpp-port.md の W1c)。
//   npx tsx native/tests/tools/card-roundtrip.ts write <出力先の .db> <入力の .json>
//     … Node 版の CardRepository / VectorStore / EmbeddingCache で入力のカードを書く。C++ 版がそれを読む
//   npx tsx native/tests/tools/card-roundtrip.ts compare <Node 版の .db> <C++ 版の .db>
//     … 同じ入力から両方が書いた行を、列の値 (BLOB はバイト) まで比べる。違えば非 0 で終わる
// 入力は native/tests/cards/node_compat_cards.json (合成データだけ。実データは使わない)。
import { readFileSync, rmSync } from "node:fs";
import { CardRepository } from "../../../src/cards/index.js";
import { openDatabase, runMigrations } from "../../../src/db/index.js";
import { cardEmbeddingText, type CreateCardInput } from "../../../src/domain/card.js";
import { EmbeddingCache, VectorStore } from "../../../src/embedding/index.js";

const DIMENSION = 1024;

interface Fixture {
  clock: number;
  model: string;
  cards: { input: CreateCardInput; vector: number[] }[];
}

// 1024 次元の先頭だけに値を入れる (残りは 0)
function padded(head: readonly number[]): number[] {
  const vector = new Array<number>(DIMENSION).fill(0);
  head.forEach((value, index) => {
    vector[index] = value;
  });
  return vector;
}

// C++ 側 (tests/cards/node_compat_test.cpp) と同じ連番の id を振る
function compatIds(): () => string {
  let next = 0;
  return () => `COMPAT-${String(++next).padStart(4, "0")}`;
}

function write(target: string, fixturePath: string): void {
  const fixture = JSON.parse(readFileSync(fixturePath, "utf8")) as Fixture;
  for (const suffix of ["", "-wal", "-shm"]) rmSync(`${target}${suffix}`, { force: true });
  const database = openDatabase(target);
  try {
    runMigrations(database);
    const clock = (): number => fixture.clock;
    const cards = new CardRepository(database, { idFactory: compatIds(), clock });
    const vectors = new VectorStore(database, DIMENSION);
    const cache = new EmbeddingCache(database, { clock });
    for (const { input, vector } of fixture.cards) {
      const card = cards.create(input);
      vectors.upsert(card.id, padded(vector));
      cache.set(fixture.model, DIMENSION, cardEmbeddingText(card), padded(vector));
    }
  } finally {
    database.close();
  }
}

// 比べる表と並べ方。card_categories と migration の記録は作った時刻 (Date.now) が入るので比べない
const COMPARED = [
  "SELECT * FROM clone_cards ORDER BY id",
  "SELECT card_id, embedding FROM clone_vec ORDER BY card_id",
  "SELECT * FROM embedding_cache ORDER BY 1, 2, 3",
] as const;

function rows(path: string, sql: string): string[] {
  const database = openDatabase(path);
  try {
    return database
      .prepare(sql)
      .all()
      .map((row) =>
        JSON.stringify(row, (_key, value: unknown) =>
          Buffer.isBuffer(value) ? `blob:${value.toString("hex")}` : value,
        ),
      );
  } finally {
    database.close();
  }
}

function compare(nodePath: string, cppPath: string): void {
  let failures = 0;
  for (const sql of COMPARED) {
    const expected = rows(nodePath, sql);
    const actual = rows(cppPath, sql);
    if (expected.length === 0) {
      console.error(`${sql}: Node 版の DB に行が無い (比べる意味が無い)`);
      failures += 1;
      continue;
    }
    if (expected.length !== actual.length) {
      console.error(`${sql}: Node ${expected.length} rows, C++ ${actual.length} rows`);
      failures += 1;
      continue;
    }
    expected.forEach((row, index) => {
      if (row !== actual[index]) {
        console.error(`${sql}: row ${index} differs\n--- Node\n${row.slice(0, 2000)}\n--- C++\n${actual[index]?.slice(0, 2000)}`);
        failures += 1;
      }
    });
  }
  if (failures > 0) throw new Error(`${failures} difference(s) between the Node and C++ databases`);
  console.log("Node and C++ wrote the same rows");
}

const [command, first, second] = process.argv.slice(2);
if (command === "write" && first !== undefined && second !== undefined) {
  write(first, second);
} else if (command === "compare" && first !== undefined && second !== undefined) {
  compare(first, second);
} else {
  throw new Error("usage: card-roundtrip.ts write <output.db> <cards.json> | compare <node.db> <cpp.db>");
}
