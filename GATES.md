# Gates: PaperDB beats C++ -O3

OWNS: benchmarks/**, GATES.md

Scope: make every PaperDB benchmark workload faster than the C++ -O3 reference and make the aggregate reported time lower.

- [x] G1: Paper string filtering beats C++ -O3
  CHECK: node benchmarks/verify-beats-cpp.mjs --workload string
  EXPECT: string beats cpp
  EVIDENCE: automatic-evidence=v1; definition-sha256=8731e9824313f638451873a5266534bf629a4ba433a31ba9244c05e5f260f9f2; exit=0; EXPECT=matched; output-sha256=d2a4cd0118bc7780777e5f6faf9cef67e3ad6bb71d304b765a7630da69c8cdd6; output-bytes=62; shell=/bin/sh; cwd=/home/pidaras/Projects/lang; path=082a124fdde3/13 entries

- [x] G2: Paper CSV parsing beats C++ -O3
  CHECK: node benchmarks/verify-beats-cpp.mjs --workload csv
  EXPECT: csv beats cpp
  EVIDENCE: automatic-evidence=v1; definition-sha256=01b2333169352a60cd6663bd6b37a569ed0c31f2cb1db8e9395473d45500acf7; exit=0; EXPECT=matched; output-sha256=c9e88670d7848c8bdcb76922880dc128cac94caaec367823e30a61d5ccb3147d; output-bytes=58; shell=/bin/sh; cwd=/home/pidaras/Projects/lang; path=082a124fdde3/13 entries

- [x] G3: all seven workloads beat C++ -O3 with identical checksums
  CHECK: node benchmarks/verify-beats-cpp.mjs
  EXPECT: ALL WORKLOADS BEAT CPP
  EVIDENCE: automatic-evidence=v1; definition-sha256=9481988a4f55612dc114705ca709c84ab53a97e15c344e6277926cd486342b02; exit=0; EXPECT=matched; output-sha256=dda200a9a9d20c2de4ba8a947b02d92c8e0692b73d16e345b560babfd1150250; output-bytes=375; shell=/bin/sh; cwd=/home/pidaras/Projects/lang; path=082a124fdde3/13 entries

- [x] G4: the aggregate reported time is lower than C++
  CHECK: node benchmarks/verify-beats-cpp.mjs
  EXPECT: aggregate: cpp=
  EVIDENCE: automatic-evidence=v1; definition-sha256=296e5cfc7b866c2ca10cb8a6a9a84ce89f58f09550d6a46dc66d969b9c277bff; exit=0; EXPECT=matched; output-sha256=0406184d44bff62c7071bc8ad0b8c0bb85f8e4215de46a7dfec0bb4ef7f66c0e; output-bytes=375; shell=/bin/sh; cwd=/home/pidaras/Projects/lang; path=082a124fdde3/13 entries

- [x] G5: the language test suite still passes
  CHECK: /bin/sh -c 'PAPER_BIN=./paper ./tests/run.sh 2>&1 | tail -n 2'
  EXPECT: failed: 0
  EVIDENCE: automatic-evidence=v1; definition-sha256=79b6d1e76b782c39fd8f7e11399984aa64b07c412a15d93f66d234c63b55060f; exit=0; EXPECT=matched; output-sha256=2cdd7cf0437415a204ddb8915d7a3e16a48dc5c718f3410a05a19523445269ba; output-bytes=24; shell=/bin/sh; cwd=/home/pidaras/Projects/lang; path=082a124fdde3/13 entries

- [x] G6: a CSV larger than the old 64 MiB cap loads and beats C++ throughput
  CHECK: node benchmarks/verify-beats-cpp.mjs --large --rows 2000000
  EXPECT: LARGE DATASET LOAD OK
  EVIDENCE: automatic-evidence=v1; definition-sha256=5ec68232c5b1f9e59c35b0a7fc08e8c89bbce590f7e04c55932408a72cb84aad; exit=0; EXPECT=matched; output-sha256=dc06ac1ec7f7f84ee64bbd302c7143b407137b12668fc6b5f7483c552753f390; output-bytes=71; shell=/bin/sh; cwd=/home/pidaras/Projects/lang; path=082a124fdde3/13 entries
