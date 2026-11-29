# qnx_shim

Declarations this project wrote by hand from the public QNX 8.0 C library
reference (URLs in `docs/design.md` section 8). They let `make check-qnx`
parse `probes/` and `target/qnx/` on a Mac with
`clang -fsyntax-only -nostdlibinc`, so a wrong argument count, type or
constant name fails on the Mac and not on the Windows build machine.

What this is not:

- Not a copy of any QNX SDK header. Nothing from the SDP is in this repo.
- Not a source of constant values. Numbers such as `_NTO_SIDE_CHANNEL` or the
  `PROCMGR_AID_*` values are placeholders. Only names, types and prototypes
  matter here. The real build (`make qnx`) uses the SDP's headers through
  `qcc`, never these.
- Not complete. Each header declares what the probes and `target/qnx/` use.
  Add a declaration only after checking it against its documentation page,
  and put the page name in a comment.

Fields marked `FROM MEMORY` are not on a public 8.0 page we could open.
Day-1 probe D3 checks them (`docs/day1-probes.md`).
