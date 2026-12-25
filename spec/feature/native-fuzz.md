# C++ 版の fuzz

## 目的

Genius は、HTTP の要求・ほかのサービスの応答・LLM の答え・transcript と Markdown のファイルなど、自分では書いていないものを読む。
C++ 版 (`native/`) では、読み取りの誤りがメモリの破壊やプロセスの停止になりうる。壊れた入力でも落ちないことを、
入力の見本の全件実行と libFuzzer の 2 つで確かめる (AIFormat の RULE_CODE_CPP §C3.8)。

## 入口と見本

Traceability ID: `SPEC-GENIUS-NATIVE-FUZZ` {#SPEC-GENIUS-NATIVE-FUZZ}

- 入口は `native/fuzz/<モジュール>/fuzz_<対象>.cpp`、見本は `native/fuzz/<モジュール>/corpus/<対象>/` に置く。

  | 対象 | 読むもの |
  |---|---|
  | `js_text`・`json_text` | 壊れたものを含む UTF-8、JS の数・日時、JSON |
  | `api_request` | HTTP の要求 1 件 (Origin・Content-Type・経路・クエリ・本文) |
  | `api_replies` | Genius 自身の API の応答と、CLI・MCP・評価が受ける入力 |
  | `config_file`・`http_url` | `genius.config.json` と、設定・Origin の URL |
  | `service_catalog`・`registration_reply` | Excubitor の catalog と、Elegantia の登録の応答 |
  | `card_reply`・`question_reply`・`proposal_reply` | LLM の答え (カード・質問と回答の整形・outcome の案) |
  | `completion_reply`・`embed_reply` | Ollama の応答 |
  | `chat_replies`・`session_status_reply` | Concordia の応答 |
  | `memoria_replies`・`lifelog_replies` | Memoria の応答 |
  | `outcome_reply` | 「結果は?」への人の返信 |
  | `markdown_text`・`transcript_file`・`review_manifest`・`transcript_tail` | 取り込み元のファイルと、会話の末尾の判定 |
  | `reader_cursor`・`stored_vector` | DB に残した cursor とベクトル |
  | `gold_file`・`arguments`・`stdio_lines` | 評価の正解データ、コマンドラインの引数、MCP の標準入力 |

- 見本は合成したものだけを置く。本物の会話・カード・応答を写さない。
- `ctest` は `fuzz_corpus_<対象>` (ラベル `sanitize`) で見本を全件流す。コンパイラを選ばず、CI のサニタイザ付きのビルドでも回る。
- Node 版と同じように入力を断る例外 (`ParseError`・`SourceReaderError` など、入口に名前を書いたもの) は合格とする。
  それ以外の例外が入口の外へ出たら、クラッシュと同じく失敗とする。移植した関数は決まった例外で断る約束なので、
  §C3.8 の「例外の送出もクラッシュと同じく失敗」はこの範囲で読む。
- 入口は落ちないことに加えて、書いて読み直すと同じ値になることなど、どの入力でも守る性質を確かめる。
- 応答を読む入口は、偽の `net::Fetch` に見本を返させる。外へは繋がない。
- 落ちた入力は、直した変更と一緒に見本へ足す。
- 見本の拡張子は `.txt` か `.bin` にする。`.json` や `.md` にすると、壊れた中身をソースや文書を集める道具 (Anatomia など) が読みに行くため。

## libFuzzer で回す

clang で `GN_FUZZ` を付けると、依存も含めて ASan・UBSan 付きでビルドする。

```sh
cmake -S native -B native/build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGN_FUZZ=ON -DGN_BUILD_TESTS=OFF \
  -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19
cmake --build native/build-fuzz
mkdir -p new-inputs
native/build-fuzz/fuzz/gn_fuzz_json_text -max_total_time=60 new-inputs native/fuzz/json/corpus/json_text
```
