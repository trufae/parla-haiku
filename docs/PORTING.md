# Haiku port

## Build design

The C++17 UI uses Haiku's Application, Interface, Storage, Translation and
Game kits, plus native notifications. CMake builds the UI. Cargo builds the upstream
Chatmail RPC server. The executable and server live together under
`/boot/system/apps/Parla/`; the Deskbar entry launches the GUI directly.

The core submodule is pinned to Chatmail 2.69.0
(`189c007b9a343eb4639892fc3defafbf9f367da3`). Build scripts export that commit
and apply patches to a private build tree. They do not modify the submodule.
This version includes the scheduler shutdown fix previously carried as a local
patch. It also retains unencrypted email for profiles configured to allow it.
Chatmail 2.70 removes unencrypted sending and receiving.
[Chatmail 2.70 changelog](https://github.com/chatmail/core/blob/v2.70.0/CHANGELOG.md)

`0001-system-openssl.patch` adds one feature to select bundled SQLCipher without
vendored OpenSSL. Native x86_64 builds use `openssl3_devel` from HaikuPorts.
The x86 cross-build explicitly configures OpenSSL 3.5.9 for `haiku-x86` and links
it statically. The 32-bit target uses modern GCC on Haiku's hybrid x86 ABI,
not the BeOS GCC 2 ABI. Rust's standard library is cross-built for
`i686-unknown-haiku` using the pinned nightly and `rust-src`.

Both paths preserve TLS verification and core's OpenPGP implementation.
System root certificates come from Haiku's `ca_root_certificates` package;
`openssl-probe` includes Haiku's certificate directory.

## UI and lifecycle

- Standard menus, system fonts/colors and layout spacing; resizable split view.
- Worker-owned nonblocking pipes. GUI callbacks are posted to the window looper.
- RPC request IDs, per-request timeouts, bounded request/response buffers, and
  independent stderr draining. A timed-out send is never automatically retried.
- Account/chat generation checks discard stale conversation responses.
- Message reads are acknowledged only while the window is active and a full row
  is in the viewport. Oversized rows are not automatically marked read.
- Draft text, attachments and replies are retained locally across navigation and
  quit. A batch of attachments is queued in order. Each successful reply from
  core removes that file from the draft, with the caption and reply applied to
  the first file. Profile and message data remain owned by Chatmail.
- Attachments open only on an explicit user action with confirmation.
- Notifications omit message bodies. No web content or remote images execute.

## Verification

`ctest --test-dir build/gui --output-on-failure` runs transport tests against a
real child process: fragmented JSON, Unicode, full stderr pipe, concurrent calls,
nonblocking event polling, timeout, EOF, invalid JSON and restart.

`tests/core_smoke.py` launches the real core with a temporary account directory.
It uses local-only test transports to verify profile configuration storage,
Unicode, queued sends, chat/message list shapes, attachment copying and deletion.
It never starts network I/O.

The x86_64 workflow additionally launches the native window and verifies a
successful handshake with the bundled core. The x86 cross-build checks that
both executables are ELF32 before packaging, then executes the server's actual
P-256 multiplication/squaring code at all four 4-byte stack alignments under
qemu-i386. A complete 32-bit Haiku runtime test is still required separately.

Live relay provisioning, cross-device delivery/read receipts, backup restore,
and secure-join must be exercised on Haiku with another Delta Chat client before
publishing a stable release. No real user account is used by CI.

## Remaining parity work

The Haiku client shares Chatmail's messaging protocol with desktop Parla.
Powergram is a Telegram client. Its native interaction patterns are relevant
even where its service has different capabilities. [Powergram feature list](https://github.com/idumych/Powergram#what-works)

| Workflow | Haiku implementation and remaining work |
| --- | --- |
| Chat navigation | Native split view, quick switcher, history search, quoted-message jumps, pinned messages, and earlier/newer pages. Adaptive single-pane navigation and chat folders are still open. |
| Messages | Reply, edit, react, forward, save for later, and delete for everyone when eligible. Markdown display, inline text selection, drag-to-forward, multi-message actions, and scheduled sending are still open. |
| Media | Inline still images, an image viewer, an audio player, and a shared media browser. Video opens externally. Recording, animated stickers, editable sticker packs, and voice transcription are still open. |
| Contacts and groups | Contact selection, vCard review and import, profile card export, group management, channels, QR invitations, disappearing-message timers, and single locations. Live location sharing and group mentions are still open. |
| Polls and apps | Native Digues polls and quizzes. General Webxdc execution needs a Haiku sandbox and runtime. |
| Desktop integration | Native notifications, menus, theme colors and fonts, Tracker panels, and local draft saving. A Deskbar unread indicator, translated interface, and desktop Parla's encrypted ZIP vault remain open. |
| Calls and service features | Calling is still open. Telegram phone login, usernames, forum topics, presence, and server-side scheduling would require service features outside this Chatmail client. |

Branding is provisional. Update `src/Branding.h` and `data/Parla.rdef` together;
keep the settings folder ID stable to preserve existing profiles.

## Network dependency patches

The core's Iroh dependencies need explicit Haiku support in addition to the SSL
build fix. `scripts/patch-crates.py` downloads the exact versions/checksums from
upstream's lockfile, applies the small patches in `patches/crates`, and substitutes
local paths without changing dependency versions. Cargo still uses `--locked`.

- `iroh-quinn-udp`: select upstream's portable UDP implementation on Haiku, and
  fix its send return type. UDP remains functional; ECN, packet batching and
  segmentation offload are unavailable on this path.
- `netdev`: enumerate IPv4/IPv6 interfaces with Haiku's `getifaddrs`, including
  native address lengths and link flags.
- `netwatch`: compare interface snapshots every five seconds instead of using
  unsupported route sockets. Gateway discovery/automatic router port mapping
  is unavailable; ordinary sockets and Iroh relays remain enabled.

These patches do not alter TLS, certificate verification or message encryption.

## Native Rust toolchain issue

Haiku Rust 1.94.1 failed during host build-script/procedural-macro links: GNU ld
reported “ELF section name out of range” for a `syn` archive, and Clang/LLD
reported “invalid symbol index” in `aho-corasick`. Changing linkers did not
resolve the object-file problem. CI therefore cross-compiles the x86_64 core
with the pinned Linux Rust toolchain and executes the result inside a Haiku VM.
The GUI still builds natively there; transport tests, real-core offline tests,
package creation and a window/core handshake all run in Haiku. A screenshot is
included in the x86_64 artifact for visual inspection.

The cross-built core links pinned OpenSSL 3.5.9 statically on both architectures.
The native `build-core.sh` path selects the system OpenSSL development package
for developers investigating/updating the native Rust toolchain.

## 32-bit crypto stack ABI (0.1.3)

The 0.1.2 RPC server's device backtrace stopped at image offset `0xfee921`:
`movaps %xmm7,-0x148(%ebp)`, inside ring 0.17.13's `fiat_p256_mul`.
Its caller at `0xff5529` is `p256_mul_mont`; return address `0xff5553`
matches the next frame. Compiling the pinned C source with Haiku GCC 13.3
reproduces the function's instruction sequence.

Haiku's 32-bit calling convention permits 4-byte stack alignment. The Rust
caller uses that convention, but ring enables `-msse2` on its C compilation
without stack realignment. GCC's generated aligned SIMD spills can fault when
those C functions are entered from Rust. This is independent of the installed
CPU supporting SSE2; removing OpenSSL assembly alone does not fix it.

`patches/crates/ring-0.17.13.patch` enables `-mstackrealign` only for Haiku x86.
This preserves the native ABI and cryptographic algorithms. It applies to all
ring C code, covering squaring and other functions with the same requirement.
No TLS or certificate checks are disabled. The core now retains symbols and
line tables instead of stripping all names from device backtraces.

`tests/x86_stack_alignment.py` reconstructs the ELF load image and calls its
OS-independent P-256 entry points from a minimal Linux syscall harness. It
checks multiplication and squaring against a modular-arithmetic oracle for
stack offsets 0, 4, 8 and 12. No Haiku syscalls, dynamic-loader behavior or
network operations are emulated by this test. The release workflow runs it
against the newly built 32-bit server, not a separately compiled test version.

A hash-checked negative control is available with `--legacy-0.1.2` on the
server extracted from `parla_x86-0.1.2-2-x86_gcc2.hpkg`. Both entry points in that
binary pass at offset 0 and reproduce SIGSEGV at offsets 4, 8 and 12. The patched
C source passes all eight cases with correct results using the same compiler.
