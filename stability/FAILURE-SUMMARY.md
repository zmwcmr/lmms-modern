# 失败聚类摘要

生成时间：2026-11-29 10:47:10；失败用例总数：195

| 次数 | 状态 | 新增 | 签名 | 最近样例 |
|---|---|---|---|---|
| 85 | fail |  | wav missing | `s-tiny-288963/tiny-289062` |
| 36 | timeout |  | timeout 30.0s | `fz-fuzz_xml-519800/fuzz-000126` |
| 16 | timeout |  | timeout 15.0s | `fz-fuzz_xml-595778/fuzz-000246` |
| 10 | timeout |  | timeout 180.0s | `asan-fuzz_numbers-948784/num-000008` |
| 4 | timeout |  | timeout 45.0s | `asan-fuzz_xml-955267/fuzz-000061` |
| 4 | crash |  | *** LMMS received SIGSEGV (11) - backtrace: | `plug-medium-331129/medium-331139` |
| 4 | sanitizer |  | runtime error: signed integer overflow: 12 + 2147483647 cannot be represented in type 'int' | `asan-fuzz_numbers-936539/num-000002` |
| 4 | sanitizer |  | runtime error: signed integer overflow: 2147483647 + 12 cannot be represented in type 'int' | `asan-num2/num-000013` |
| 3 | crash |  | timeout after 90.0s; killed by signal 9 | `plug-tiny-341315/tiny-341347` |
| 3 | crash |  | timeout after 60.0s; killed by signal 9 | `s-tiny-292945/tiny-292947` |
| 2 | sanitizer |  | sanitizer/runtime error markers: SUMMARY:  | `smoke1/tiny-000003` |
| 2 | timeout |  | timeout 25.0s | `asan-fuzz_xml-926326/fuzz-000072` |
| 2 | crash |  | signal 9 | `asan-fuzz_samples-936539/sample-000035` |
| 2 | crash |  | timeout after 150.0s; killed by signal 9 | `plug-medium-338443/medium-338452` |
| 2 | crash |  | signal 15 | `asan-fuzz_numbers-955267/num-000023` |
| 2 | sanitizer |  | runtime error: signed integer overflow: 768 + 2147483647 cannot be represented in type 'int' | `asan-fuzz_numbers-924496/num-000032` |
| 2 | sanitizer |  | runtime error: signed integer overflow: 2147483647 + 191 cannot be represented in type 'int' | `asan-fuzz_numbers-924496/num-000054` |
| 1 | sanitizer |  | sanitizer/runtime error markers: SUMMARY: ; exit code 1 | `smoke1/tiny-000002` |
| 1 | crash | **新** | *** LMMS received SIGABRT (6) - backtrace: | `asan-fuzz_xml-958864/fuzz-000026` |
| 1 | crash |  | killed by signal 9; wav missing | `s-small-298355/small-299392` |
| 1 | crash |  | killed by signal 9; wav invalid: ValueError: truncated chunk | `s-small-298355/small-299393` |
| 1 | crash |  | killed by signal 15; wav missing | `plug-tiny-356768/tiny-356781` |
| 1 | crash |  | malloc(): unaligned tcache chunk detected | `s-tiny-205107/tiny-205137` |
| 1 | sanitizer |  | runtime error: signed integer overflow: 2147483647 + 768 cannot be represented in type 'int' | `asan-fuzz_numbers-924496/num-000035` |
| 1 | timeout |  | timeout 60.0s | `asan-fuzz_numbers-924496/num-000047` |
| 1 | crash |  | killed by signal 15; wav invalid: ValueError: truncated chunk | `s-small-216303/small-217309` |
| 1 | render_error |  | pure virtual method called | `replay-207435/replay-afp-note-offset-crash` |
| 1 | crash |  | timeout after 240.0s; killed by signal 9 | `plug-tiny-347441/tiny-347442` |
| 1 | timeout |  | timeout 120.0s | `asan-num2/num-000010` |

### wav missing

- `s-tiny-288963/tiny-289062`: wav missing
- `s-tiny-288963/tiny-289060`: wav missing
- `s-tiny-288963/tiny-289061`: wav missing
- `s-tiny-288963/tiny-289059`: wav missing

### timeout 30.0s

- `fz-fuzz_xml-519800/fuzz-000126`: timeout 30.0s
- `fz-fuzz_xml-518779/fuzz-000001`: timeout 30.0s
- `fz-fuzz_xml-517760/fuzz-000014`: timeout 30.0s
- `fz-fuzz_numbers-515187/num-000024`: timeout 30.0s

### timeout 15.0s

- `fz-fuzz_xml-595778/fuzz-000246`: timeout 15.0s
- `fz-fuzz_xml-593441/fuzz-000294`: timeout 15.0s
- `fz-fuzz_xml-592945/fuzz-000295`: timeout 15.0s
- `fz-fuzz_xml-592945/fuzz-000291`: timeout 15.0s

### timeout 180.0s

- `asan-fuzz_numbers-948784/num-000008`: timeout 180.0s
- `asan-fuzz_numbers-947269/num-000035`: timeout 180.0s
- `asan-fuzz_numbers-947269/num-000004`: timeout 180.0s
- `asan-fuzz_numbers-943193/num-000073`: timeout 180.0s

### timeout 45.0s

- `asan-fuzz_xml-955267/fuzz-000061`: timeout 45.0s
- `asan-fuzz_xml-939528/fuzz-000105`: timeout 45.0s
- `asan-fuzz_xml-933529/fuzz-000049`: timeout 45.0s
- `asan-fuzz_xml-926699/fuzz-000001`: timeout 45.0s
