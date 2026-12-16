# Parla for Haiku

A native C++17 / Haiku Interface Kit client using the real Chatmail core,
for chatting with Delta Chat users. No GTK, Qt, WebView or Electron UI.
The name and artwork are provisional.

**Development preview:** Live account setup and interoperability still need testing on Haiku. This is
not yet feature-complete with [Parla](https://github.com/trufae/parla).

## What is implemented

- Native menus, split views, keyboard shortcuts, system colors and fonts,
  Tracker file panels and drops, and configurable desktop notifications.
- New Chatmail profiles, existing email accounts, second-device setup codes,
  multiple profiles and backup import/export.
- One-to-one chats, groups and broadcast channels, scannable invitations,
  known-contact picking, contact cards, and group membership controls.
- Chat and message search, a quick chat switcher, first-unread navigation,
  quoted and pinned message jumps, and a per-conversation media browser.
- Replies, edits, forwarding, Saved Messages, reactions, delete for me or
  everyone, delivery states and send retry. Chat actions include pinning,
  muting, archiving, read/unread and disappearing-message timers.
- A multiline composer with automatic draft saving and multiple attachments
  per draft. Parla queues the files as separate messages and uses the caption
  and reply on the first file.
- A private stdio JSON-RPC subprocess, with asynchronous I/O, timeouts and
  bounded buffers. Account databases and keys remain owned by Chatmail core.

Use **Profile → New profile** to create an identity, then exchange invitation
links with another Delta Chat user using **Copy my invitation** and
**Chat → Join invitation**. **Show my invitation code** displays a QR code.
Enter sends and Shift+Enter inserts a newline by default. Change the send key
under **Profile → Preferences**. The Message menu can open a downloaded
attachment in its associated application after confirmation.
Errors appear in a native alert. **Profile → Diagnostics** shows RPC methods,
request IDs, timings, core events and live server stderr. Pause updates to take a
photo, or copy the report. Bounded `diagnostics.log` and `diagnostics.previous.log`
files are kept in Parla's settings directory. RPC passwords, setup codes and
message bodies are not dumped; core logs can include account/server metadata.

**Profile settings** shows relay addresses and setup status, with separate
Chatmail/email/device-transfer recovery actions. **Profile appearance** edits
your bio and picture. **Delete this profile** removes
its local database and attachments after confirmation. **Open accounts folder**
opens the actual directory in Tracker. By default it is
`/boot/home/config/settings/Parla/accounts`; Parla passes this explicitly to the
server as `DC_ACCOUNTS_PATH`. An explicit environment override is respected.

The composer is compact, the chat list displays avatars and previews, and message
timestamps and delivery states appear in a smaller footer.

### Conversation media and actions

- Downloaded pictures, GIFs and stickers have inline previews and a resizable
  viewer. Haiku's installed image translators determine supported formats.
  Animations show a still frame. The viewer can open the original externally.
- Downloaded voice messages and audio open in a native player with play,
  pause and stop. Playback uses Haiku's installed media decoders.
- Previews are decoded on a worker, requested only for visible messages, and
  cached as thumbnails (64 entries, at most 320 × 240 each). Encoded files and
  translated rasters are each limited to 32 MiB for previews.
- **☺** in the composer, or **Message → Insert emoji** (Alt+E), opens a
  searchable emoji picker. Paste other emoji, including skin tones and joined
  sequences, into its separate input field.
- Right-click a message to **Reply** or **React**. A reply banner names the
  original sender and stays visible alongside attachments. Each has its own
  cancel button. Reply-only drafts and their labels survive chat/profile changes
  and restarts. Selecting an existing reaction toggles it without removing your
  other emoji; the picker also offers **Remove my reactions**.
- **Message → Attach sticker** sends a selected image as a Chatmail sticker.
  It is staged in the composer, with the same Send/cancel flow as other files.
- **Profile → Manage relays** lists transport addresses and servers, accepts a
  relay's `DCACCOUNT` invitation link, and removes a selected relay after
  confirmation. Parla checks the current list and keeps the last relay.
- **Profile → Storage and previews** clears disposable preview memory or
  disables inline previews. The visibility preference is saved. It explains how
  to free disk space without deleting Chatmail-owned blobs behind its back.

Animated previews, sticker packs, recording, and embedded video still need
implementation. Videos open in the native associated application.

### Polls

Choose **Message → New poll** to create a single-answer poll, a multiple-answer
poll, or a quiz. Open the poll message to vote, retract a vote, or view results.
Use **Refresh** in the poll window to fetch new votes. The creator can stop the
poll and publish final results.

Polls exchange the same status updates as Parla desktop and
[Digues Poll 1.0.0](https://github.com/mguellsegarra/digues/tree/8df76f625d55c36a5f3a10dbbf13e43f64695579/app-catalogue/apps/digues-poll).
The bundled GPL-3.0-or-later archive lets recipients vote in compatible Webxdc
clients. Parla for Haiku renders the poll natively. Anonymous ballots use a
local, per-poll identifier and omit the voter's display name from the ballot.

## Packages and architectures

Download the [0.1.5 preview](https://github.com/trufae/parla-haiku/releases/tag/v0.1.5)
for both 64-bit and 32-bit packages, with checksums and test notes. It adds
fixes for blocking network sockets and lost Rust runtime wakeups, reliable
profile switching/deletion,
separate SMTP diagnostics, and a shorter composer with distinct bubble colors.
The 32-bit crypto fix and
**Deskbar → Applications → Parla** entry remain included. The original `parla-0.1.0-1-x86.hpkg` had incorrect
architecture metadata and cannot be installed on standard hybrid Haiku.

The [Actions workflows](https://github.com/trufae/parla-haiku/actions) produce:

| Architecture | Build | Artifact |
| --- | --- | --- |
| `x86_64` | Cross-built core; native GUI build and runtime tests in Haiku R1/beta6 | `parla-haiku-x86_64` |
| `x86` (32-bit) | Linux cross-compiler, Haiku hybrid ABI, modern GCC | `parla-haiku-x86` |
| Linux `x86_64` | Ubuntu 24.04, Hokku, X11 and Wayland smoke tests | `parla-linux-x86_64` |

Download an artifact from a **successful** run, unzip it, and open the `.hpkg`
in Haiku to install it. The application is added to **Deskbar → Applications → Parla**. The 32-bit build
uses the modern `x86` secondary ABI; it is not a GCC 2 / BeOS binary.
Its package is named `parla_x86` and declares `architecture x86_gcc2`, matching
the host OS. The `haiku_x86` dependency supplies its secondary ABI runtime.
Cross-compilation alone does not verify execution on a 32-bit Haiku system.

The Linux artifact is `Parla-<version>-x86_64.AppImage`. It includes the
Hokku libraries, image translators, fonts, Digues poll and pinned Chatmail RPC
server. It targets x86-64 Linux desktops with glibc 2.39 or newer and uses the
host's display server and certificate trust store. Mark the AppImage
executable to run it. Set `APPIMAGE_EXTRACT_AND_RUN=1` on systems without FUSE.
Hokku's Linux backend currently lacks drag-and-drop from other applications,
video decoding and Opus playback.

The release publisher includes the tested AppImage and its checksum alongside
the Haiku packages. For the next release, set `runs.linux_x86_64` in
`docs/releases/publish.json` to the successful `Linux AppImage` workflow run at
the release's tested revision.

## Build the GUI on 64-bit Haiku

Obtain the `chatmail-haiku-x86_64-core` artifact from a successful workflow run
for the same source revision, and unzip its `deltachat-rpc-server` into
`build/core/target/release/` after cloning:

```sh
pkgman install cmake ninja git openssl3 python3.11
git clone --recurse-submodules https://github.com/trufae/parla-haiku.git
cd parla-haiku
mkdir -p build/core/target/release
# Place the cross-built deltachat-rpc-server in that directory.
chmod +x build/core/target/release/deltachat-rpc-server
cmake -S . -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/gui -j4
ctest --test-dir build/gui --output-on-failure
python3.11 tests/core_smoke.py build/core/target/release/deltachat-rpc-server
python3.11 tests/core_network.py build/core/target/release/deltachat-rpc-server
sh scripts/package.sh
pkgman install -y "$PWD"/dist/*-x86_64.hpkg
sh tests/gui_smoke.sh
```

Packages go into `dist/`. Development launches can set `PARLA_RPC_SERVER` to
the built server path. `PARLA_SETTINGS_PATH` and `DC_ACCOUNTS_PATH` can isolate
settings and accounts for tests. Normal installed launches find the server beside the GUI.
Settings and profiles live in `~/config/settings/Parla`; do not delete that
folder without exporting a backup.

To build the core yourself on Linux, follow the Docker invocation in
[the x86_64 workflow](.github/workflows/haiku.yml) and
`scripts/cross-x86_64-core.sh`. Native Rust 1.94.1 builds on Haiku currently
produce object files rejected by both GNU ld and LLD; CI avoids that toolchain
problem by cross-compiling the core, then testing the result on Haiku.

## Cross-build 32-bit

The complete reproducible invocation is in
[`.github/workflows/haiku-x86.yml`](.github/workflows/haiku-x86.yml).
It uses Haiku's official `x86_gcc2h-r1beta5` toolchain on Ubuntu 24.04, a pinned Rust nightly
with `rust-src`, and `scripts/cross-x86.sh`. Both executables are checked for
ELF32 before package creation; the job fails if no hpkg is produced.

## Core port and verification

Chatmail core 2.69.0 is a pinned submodule. Patches are applied to an exported
build tree, leaving the submodule clean. CI cross-builds use pinned OpenSSL 3.5.9, with assembly disabled on x86 as in
HaikuPorts. The native core build script can instead link Haiku's OpenSSL 3. SQLCipher remains bundled. TLS and OpenPGP checks remain enabled.
Small, checksum-verified crate patches add Haiku networking support for Iroh.
See [docs/PORTING.md](docs/PORTING.md) for details and limitations.

The portable transport tests also run on Linux using ordinary CMake/CTest.
The offline core integration test uses temporary profiles with local-only test
transports. A separate loopback IMAP/SMTP test verifies encrypted and unencrypted
delivery, temporary rejection and retry, scheduler stop/start and deleting an
active profile. It uses local dummy credentials and sends nothing to external
recipients. Native tests submit the actual New profile, Link another device,
Existing email and Profile settings forms to an offline RPC fixture,
check selected-account defaults and error recovery, and load malformed drafts.
CI installs the hpkg, validates its Applications shortcut, and launches the
installed GUI through that shortcut with its bundled real core. Release GUI
and core binaries include debug information for useful Haiku Debugger backtraces.
The 32-bit CI also executes the built server's P-256 arithmetic under qemu-i386
at every permitted stack alignment, checking its results against known values.
This exercises the actual crypto machine code without provisioning accounts;
it does not replace a complete 32-bit Haiku runtime test.
The [porting notes](docs/PORTING.md#remaining-parity-work) track remaining
features and differences from desktop Parla and Powergram.

GPL-3.0-or-later for the client; Chatmail core is MPL-2.0. Third-party dependency
licenses remain applicable.

The 0.1.5 investigation and regression coverage are documented in
[Haiku runtime wakeups](docs/runtime-wakeup.md). Diagnostics now includes
separate incoming and outgoing connectivity, because receiving successfully
does not establish that SMTP sending works.
