// JS の数値・JSON の扱いを Node で計算して書き出す。C++ 版 (native/tests/text/js_compat_test.cpp) が同じ結果を出すか突き合わせる。
//   npx tsx native/tests/tools/js-compat.ts <出力先の .json>
// 入力はここに書いた合成の値と、決まった種から作る乱数の double だけ。
import { writeFileSync } from "node:fs";

const [target] = process.argv.slice(2);
if (target === undefined) throw new Error("usage: js-compat.ts <output.json>");

const show = (value: number): string => (Object.is(value, -0) ? "-0" : String(value));

// Number(string)
const numberInputs = [
  "", " ", "0", "-0", "+0", "0x1F", "0X1f", "0o17", "0O17", "0b101", "0B101", "-0x10", "+0x10", "0x", "0b", "0o", "0b2", "0o8", "0xg",
  "+1", "1e21", "1e-7", "1E+3", ".5", "5.", ".", "e1", "1e", "1e+", "1_000", "Infinity", "-Infinity", "+Infinity", "infinity", "INFINITY",
  "1e400", "-1e400", "1e-400", "-1e-400", "0e400", "00012", "0.1", "\u30001\u3000", "\u00a012", "\ufeff7", "\u200b7", "１２", "12abc",
  "0x1fffffffffffffffff", `0b${"1".repeat(70)}`, `0o${"7".repeat(30)}`, "123456789012345678901234567890", "4.94e-324", "2e-324", "3e-324",
  "1.7976931348623157e308", "1.7976931348623158e308", "1.7976931348623159e308", "  \n 42 \t", "0.000001", "0.0000001", "1e+21", "999999999999999999999",
  "9007199254740993", "-.5e-3", "+.5", "- 1", "1 2", "NaN", "true", "null", "0x 1", "1.2.3", "٣",
];
const numbers = numberInputs.map((input) => ({ input, output: show(Number(input)) }));

// String(number): 決まった種の xorshift で作る double のビット列
let state = 0x9e3779b97f4a7c15n;
const mask = (1n << 64n) - 1n;
function next(): bigint {
  state ^= (state << 13n) & mask;
  state ^= state >> 7n;
  state ^= (state << 17n) & mask;
  return state;
}
const view = new DataView(new ArrayBuffer(8));
const doubles: { bits: string; text: string }[] = [];
function pushDouble(value: number): void {
  view.setFloat64(0, value);
  doubles.push({ bits: view.getBigUint64(0).toString(16).padStart(16, "0"), text: show(value) });
}
for (let i = 0; i < 12000; i += 1) {
  view.setBigUint64(0, next());
  const value = view.getFloat64(0);
  if (!Number.isNaN(value)) pushDouble(value);
}
for (let i = 0; i < 4000; i += 1) {
  // 10 進で短く書ける値 (k / 10^n) と整数・ms の時刻
  const k = Number(next() % 100000000n);
  const n = Number(next() % 25n);
  pushDouble(k / 10 ** n);
  pushDouble(k * 10 ** n);
  pushDouble(1.7e12 + k / 1e4);
}
for (const value of [0, -0, 1, -1, 0.1, 1e21, 1e-7, 123e-20, 5e-324, Number.MAX_VALUE, Number.MIN_VALUE, Infinity, -Infinity, 2 ** 53, 2 ** 53 + 2]) {
  pushDouble(value);
}

// JSON.parse → JSON.stringify (indent 無し / 2)
const jsonInputs = [
  "{}", "[]", "null", "true", " false ", "0", "-0", "1e400", "-1e400", "1E-400", "12.50", "\"a\"", "{\"b\":1,\"a\":2,\"10\":3,\"2\":4,\"01\":5,\"4294967294\":6,\"4294967295\":7}",
  "{\"a\":1,\"b\":2,\"a\":3}", "{\"2\":1,\"x\":2,\"2\":3}", "{\"__proto__\":{\"x\":1}}", "[1,[2,[3,[]]],{}]",
  "\"\\u0000\\u001f\\u007f\\b\\f\\n\\r\\t\\\"\\\\\\/\\u2028\\u00e9\\ud83d\\ude00\"", "\"é😀\u2028\"", "{\"k\":[{\"a\":[]},{\"b\":{}}]}",
  "[1,]", "{\"a\":1,}", "01", "1.", ".1", "+1", "-", "--1", "1e", "[", "{\"a\"}", "{'a':1}", "\"\\x41\"", "\"\t\"", "\"\\u12\"", "\ufeff{}",
  "\u00a01", "[1 2]", "nul", "{\"a\" : [ 1 , 2 ] }\n\r\t ", "123456789012345678901234567890", "0.1e-7", "[0.30000000000000004]",
];
const json = jsonInputs.map((input) => {
  try {
    const value: unknown = JSON.parse(input);
    return { input, compact: JSON.stringify(value), pretty: JSON.stringify(value, null, 2) };
  } catch {
    return { input, error: true };
  }
});

writeFileSync(target, JSON.stringify({ numbers, doubles, json }));
