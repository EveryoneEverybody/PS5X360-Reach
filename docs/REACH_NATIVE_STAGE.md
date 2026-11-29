# PS5-REACH-01A — Native dependency staging and baseline identity

The Git v1.0.2 tag and its released executable are not equivalent source baselines. Use the pinned Git patch for the reference build; keep the release as an independent comparison artifact.

## Recovery path

The documented Castation pin 94dfef79479266c66d51b2d57314557c606dc1ce is unavailable from its public remote. The active native build calls a single historical stage verifier, `build/native-runtime-stage/tools/verify-image.py`. The identical surviving public verifier at Castation commit 4d80777336de2f67ee6ac3c7496169870ee69419 has SHA-256 96f839e544315bb2309d1b843a7ef00d072f89a80c2842f3b8b18cfb45036106. The historical pin itself was not inspected, so identity to that missing tree is not established. The verifier retains its GPL-3.0-or-later notice and is fetched, not relicensed.

The published runtime module SHA-256 e6ff45d16adf687855cc3b33b0c8a4132b6504360b221e0a34c7e99fb3ba0036 matches the v1.0.2 manifest and both public Castation and PS5_Vulkan checksum records. Local reuse is permitted only after archive and member integrity checks. This is not a source rebuild of libc.prx.

With a local checkout of the public Castation repository containing the verifier commit and the official v1.0.2 PPSA50011.zip (published digest 230359c2638f99add3972147e1690e62d8984a37c00181501680bdda7c1096c8):

```bash
python3 tools/prepare-reach-native-stage.py --castation /path/to/Castation --release /path/to/PPSA50011.zip
```

The helper writes only ignored build artifacts, refuses differing existing files, and records the exact input hashes. The old native runtime probe's full stage is not reconstructed. The normal PS5 compiler and RADV recipes still require their original pinned SDK/reference sources. Five integrity/idempotence regressions passed on Windows and Linux; actual release staging passed repeatedly.

## Published binary provenance

Official PS5X360-source-1.0.2-changes.zip digest: d9bd03469de0f858d6d3ef8ebde04771b26c6fbcad68f765b0f33bdd0f10d606. It contains 39 entries; three replacement core source files differ from the tag's patched tree. The archive build recipes reference earlier compiled candidates, object manifests, netplay d2cf527aa and dual-renderer artifacts. The full intermediate trees are not included. Do not substitute them blindly or call a tag build a byte-identical recreation of v1.0.2.

## Actual retail witness

On Linux x86-64 with llvmpipe, the unmodified Git-tag emulator patch successfully initialized and launched Halo: Reach (title 4D53085B, primary hash 17887E84979FCCC7). A 45-second runner window reported 399 refreshed and 399 submitted swaps, nine captured frames and audio submissions. The final observed frame was a starfield/nebula background. No campaign map or gameplay qualification. No frame-time percentile measurements. This is not physical PS5 runtime evidence. Raw game logs, original assets and runtime binaries are not tracked.
