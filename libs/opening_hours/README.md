# opening_hours

DirtRoam’s map engine uses this library to parse and evaluate [OSM `opening_hours`](https://wiki.openstreetmap.org/wiki/Key:opening_hours/specification) values.

- `oh/parser.hpp`, `oh/eval.hpp` — a self-contained C++23 port of the Rust
  [opening-hours-rs](https://github.com/remi-dupre/opening-hours-rs) crate by
  Rémi Dupré (dual-licensed Apache-2.0 / MIT, texts in `oh/LICENSE-*`), kept
  structurally close to the upstream sources so fixes and test vectors can be
  exchanged both ways. The upstream baseline is
  [2.1.6](https://github.com/remi-dupre/opening-hours-rs/commit/0305f536a64619932d48c4523ef5a13256d54c78)
  (2026-11-14).
- `oh/convert.*` — converts between the port's AST and the `osmoh` AST.
- `opening_hours.{hpp,cpp}` — the public `osmoh` facade and AST (MIT,
  (c) 2015 Mail.Ru Group). The editor and routing serializer use this AST.
  The facade delegates evaluation to the port.
- `opening_hours_tests/` — the map engine’s test suites, including upstream golden
  vectors (`oh_parser_tests`, `oh_eval_tests`), the legacy `osmoh` suite
  (`osmoh_tests`) and facade regression tests.

## Syncing with upstream

1. In the Rust repository, run `git diff -w <baseline>..<target> -- opening-hours/src opening-hours-syntax/src compact-calendar/src`.
   Compare the tests as well as the implementation. The local `normalize_input()`
   repairs input before parsing. The optional Rust `normalize()` operation
   that rewrites parsed rules is outside the port.
2. Port applicable changes and test vectors. Preserve existing behavior covered
   by the tests, including spaced selector lists, comment-only modifiers
   evaluating to unknown, and leap-day searches across skipped century leap
   years. A full-day fallback (`||`) must preserve upcoming transitions from
   earlier rules. The public `osmoh` printer has its own round-trip tests.
3. Run `cargo test --locked --lib -p opening-hours -p opening-hours-syntax`
   upstream. Build `opening_hours_tests` in DirtRoam and run
   `ctest --test-dir <build> -R '^opening_hours_tests$' --output-on-failure`.
   Check the editor and routing suites for changes affecting conversion or
   serialization. Update the baseline link above.
