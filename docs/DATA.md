# Data and sources

Every outside thing this project uses: where it is, what its terms are, how big it is, how to fetch it without being a nuisance, and what may never be committed or published. "Checked" means opened on Nov 30, 2026, while this file was written. "An earlier note" means a figure from a design review of Nov 30, 2026 that was not confirmed at its source.

## 1. The recorded day

| | |
|---|---|
| Address | `https://emi.nasdaq.com/ITCH/Nasdaq%20BX%20ITCH/20191230.BX_ITCH_50.gz` |
| Listing | [https://emi.nasdaq.com/ITCH/Nasdaq%20BX%20ITCH/](https://emi.nasdaq.com/ITCH/Nasdaq%20BX%20ITCH/) |
| Size | 390,561,039 bytes (Content-Length, and in the listing) |
| Last-Modified, ETag | Tue, 31 Dec 2019 05:14:46 GMT; `"a4f6cd3799bfd51:0"` |
| Ranges | `Accept-Ranges: bytes` |
| gzip trailer (last 8 bytes, read by a range request) | CRC-32 `d22430a2`, uncompressed size 862,946,629 bytes. The trailer speaks for the last gzip member and modulo 2^32; one member is assumed until the byte count below has printed the same number |
| Published checksum | the listing shows `20191230.BX_ITCH_50.gz.md5sum` (70 bytes), but opening it returned 404. So there is no checksum to compare with; size, gzip CRC and a SHA-256 computed after the download are the record |
| robots.txt on emi.nasdaq.com | none (404) |
| Terms | **none printed anywhere on emi.nasdaq.com** (root and `/ITCH/` listings, `robots.txt` 404; read Dec 22, 2026), and the ITCH FAQ that pointed to the directory now redirects to Nasdaq Data Link. The nearest Nasdaq terms are nasdaqtrader.com's "Copyright, Trademarks and Disclaimers" ([Trader.aspx?id=CopyDisclaimMain](https://www.nasdaqtrader.com/Trader.aspx?id=CopyDisclaimMain), read Dec 22, 2026; undated, copyright notice 2021): one unaltered permanent copy for personal, non-commercial use only; no copying, distribution or storage for other uses without Nasdaq's written consent; fair use preserved; silent on sample files, quoting figures and automated access. So: one local, git-ignored copy, personal and non-commercial use, checksums and aggregate counts only, never committed or redistributed. nasdaq.com's general Legal page did not answer automated requests and is unread |
| Format | BinaryFILE: 2-byte length, message, repeated. Messages with exchange timestamps. **Not packets, no arrival times, one copy** |

What was checked in the file itself: only the first 2 MB (2,097,152 compressed bytes, one range request), which hold 196,034 whole messages.

| Observation in those 196,034 messages | Value |
|---|---|
| First message | 12 bytes, System Event `O`, 03:06:32.493022567 |
| Last of the 196,034 | 09:20:16.681325010, so everything before 09:30 (the warm-up of a board run) is a few hundred thousand messages |
| System Event `S` (start of system hours) | 07:00:00.000100578 |
| Types seen | `S` 2, `R` 8,906, `H` 8,900, `Y` 8,897, `L` 6,171, `V` 1, `A` 67,717, `F` 4,377, `D` 67,744, `E` 283, `X` 469, `U` 1,701, `P` 190, `N` 20,676 |
| Lengths | each type has one length, equal to SPEC 4.3 |
| Timestamps going backwards | 0 |
| Unknown references, over-reductions, duplicate references, locate mismatches, zero shares | 0 |
| Listing markets in `R` | N 3,105; P 1,618; Q 1,545; S 1,082; G 893; Z 353; A 307; V 3 |
| Test issues (`R` authenticity `T`) | 34 |
| Highest locate | 8,906 |
| Average size with the 2-byte length | 29.1 bytes (29.6 in a larger sample of an earlier note) |

The whole day (Dec 1, 2026, `scripts/whole_day.sh`): 29,156,757 messages, 862,946,629 bytes. Types: `A` 12,210,139, `D` 11,821,540, `N` 2,241,182, `U` 1,741,672, `E` 578,839, `X` 348,198, `P` 134,385, `F` 45,058, `Y` 9,013, `H` 8,961, `R` 8,906, `L` 6,171, `C` 2,686, `S` 6, `V` 1; none of `W` `K` `J` `h` `Q` `B` `I` `O`; none unknown, none of a wrong length. Timestamps never go backwards. System events: `O` 03:06:32.493022567, `S` 07:00:00.000100578, `Q` 09:30:00.000140209, `M` 16:00:00.000061366, `E` 19:00:00.000006616, `C` 19:05:00.000009235 (the last message). There is no empty record at the end. 2,709 of the 1,741,672 replacements keep the price (a scratch script that is not in this repository; a second one, written separately at the final review, counted the same).

Fallbacks, only if this file disappears: other BX days in the same listing (2018-12-28 to 2020-01-30), or a PSX day from `/ITCH/Nasdaq%20PSX%20ITCH/` (the same date there is `20191230.PSX_ITCH_50.gz`, 531,176,933 bytes). A change of day or venue changes the volume figures in [TESTING.md](TESTING.md) section 9 and must be logged. Do not use the main Nasdaq days: the largest in that listing is 17,894,268,560 bytes compressed.

### Fetching politely

`tools/fetch_data.py` must: ask before downloading (or be given `--yes`); check free space (at least 3 GiB); use one connection; resume; identify itself with a generic client name and no personal contact details; stop on any status other than 200 or 206; never loop or retry more than 3 times with growing pauses; then verify and print the checksums. The same by hand, from the repository folder:

```sh
mkdir -p data
curl --fail --location --continue-at - --output data/20191230.BX_ITCH_50.gz \
  'https://emi.nasdaq.com/ITCH/Nasdaq%20BX%20ITCH/20191230.BX_ITCH_50.gz'
stat -f %z data/20191230.BX_ITCH_50.gz          # 390561039
gzip -t data/20191230.BX_ITCH_50.gz && echo "gzip ok"
gzip -dc data/20191230.BX_ITCH_50.gz | wc -c    # expected 862946629; if not, SPEC 6.7 and the estimates here change
shasum -a 256 data/20191230.BX_ITCH_50.gz
md5 data/20191230.BX_ITCH_50.gz
gzip -dc data/20191230.BX_ITCH_50.gz | head -c 14 | xxd   # first record: length 12, type S, event code O
```

Fetch it once. Never fetch it in CI.

## 2. Specifications

| Document | Address | Bytes | SHA-256 of the copy read |
|---|---|---|---|
| Nasdaq TotalView-ITCH 5.0, PDF created Feb 28, 2024, 36 pages | [link](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification.pdf) | 1,200,722 | `45e0531d1b4b3beb886e9618b2ab824a5aa9bda3a99c0dff03509306e68aacc3` |
| Nasdaq BX TotalView-ITCH 5.0, PDF created May 8, 2023, 29 pages | [link](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/BXTVITCHSpecification.pdf) | 840,031 | `a93d734cb2e4b9d7bedce66b32cab018f54a8105ea24c43f95c3f45dcf44058e` |
| Nasdaq BX TotalView-ITCH 5.0, PDF created Dec 13, 2018, 29 pages | [archive, Oct 29, 2020](http://web.archive.org/web/20201029014842id_/http://nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/BXTVITCHSpecification.pdf) | 959,790 | `3698a3057898e22abcbbde59d1f8e3e2b51b408c4f0462ebaf2534a24a59f588` |
| Nasdaq TotalView-ITCH 5.0, PDF created Dec 13, 2018, 34 pages | [archive, July 13, 2019](http://web.archive.org/web/20190713085337id_/https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification.pdf) | 1,044,890 | `2c4037564bd869ab09d3b4c869b956fb74ef584249ef8d1bfc6c020d1d61ac96` |
| MoldUDP64 V 1.00, 6 pages | [link](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/moldudp64.pdf) | 86,837 | `96cdd02b8728a441cb970d1371a96e73c01e1edaffb2891d43667e2a0ad8add5` |
| BinaryFILE 1.00, 2 pages | [link](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/binaryfile.pdf) | 84,384 | `a1f443400728b3ce44953e9ae263e4846fe6ad68420e7a635829872aefdfff60` |

Priority of resting orders on BX: [SR-BX-2018-058, Federal Register, Dec 4, 2018](https://www.federalregister.gov/documents/full_text/text/2018/12/04/2018-26273.txt), footnote 12 (read; a government text, no copy needed).

nasdaqtrader.com answers a script challenge instead of the file when several requests come quickly. Open the PDFs one at a time in a browser and save them outside the repository. Do not script around the challenge. The PDFs are Nasdaq's: link to them, do not commit them.

## 3. Outside check on volume

| | |
|---|---|
| Address | [market_history_2019.csv](https://cdn.cboe.com/resources/us/equities/market-statistics/historical-market-volume/market_history_2019.csv), from Cboe's [historical market volume](https://www.cboe.com/markets/us/equities/market-statistics/historical-market-volume) page |
| Size, SHA-256 of the copy read | 659,899 bytes, `a4f2495c952fff817f5d6d8b8b28ee940e38a889edf8dcf92646cc05fec960c4` |
| Used | one row: 2019-12-30, "NASDAQ BX (B)", shares, dollars and trades by tape. The figures are in [TESTING.md](TESTING.md) section 9 |
| Terms | Cboe's "Terms and Conditions for Use of Cboe Websites" ([cboe.com/terms](https://www.cboe.com/terms), last updated Nov 16, 2022, read Dec 22, 2026): one downloaded copy of site Materials for personal non-commercial use with notices kept; otherwise no copying, distribution, derivative works or "use to verify or correct other data" without written consent, except fair use; silent on quoting figures, automated access and rate limits. The statistics page itself says "If using this data in a published report, please cite Cboe Exchange, Inc. as the source" (read the same day; by section 1 of the terms a page's own terms govern), and `www.cboe.com/robots.txt` does not cover it (cdn.cboe.com refused a robots.txt request, 403). So the CSV stays a single local copy, and only four shares figures, four dollar figures and four trade counts are quoted, in TESTING 9, with a link to the file and Cboe Exchange, Inc. named as the source |
| Never | commit the CSV |

## 4. Board documents

For SPEC sections 16 and 17, which are designed and not built.

| Document | Address | Checked |
|---|---|---|
| W5500-EVB-Pico page | [docs.wiznet.io](https://docs.wiznet.io/Product/Chip/Ethernet/W5500/w5500-evb-pico) | pin map, features |
| W5500 datasheet 1.1.0, 67 pages | [PDF](https://docs.wiznet.io/img/products/w5500/W5500_ds_v110e.pdf), SHA-256 `7b826b808084ccd986bcc22904c00a07a508ef42fb93d079fe7150a4c4f1a63d` | SPI clock, interrupts, commands, buffers, no time stamps, no auto-MDIX |
| RP2040 datasheet, build Nov 19, 2026, 615 pages | [PDF](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf) | timer, counters, USB, SRAM |
| UM1974 Rev 11, Aug 2025 (Nucleo-144) | [PDF](https://www.st.com/resource/en/user_manual/um1974-stm32-nucleo144-boards-mb1137-stmicroelectronics.pdf) | NUCLEO-F439ZI has Ethernet; JP6 and JP7 |
| STM32F439 datasheet | [PDF](https://www.st.com/resource/en/datasheet/stm32f439zi.pdf) | PTP paragraph 3.31 |
| RM0090 Rev 22, May 2026, 1,741 pages, 21,385,881 bytes | [PDF](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf), SHA-256 `f3ff2322eec21f4e49081f68481b764506eee81dba6031bc767e2f8955b27cca` | time stamps (33.5.3, 33.5.9), enhanced descriptors (33.6.7, 33.6.8), CCM RAM (2.3.1) |
| SparkFun product page | [DEV-19958](https://www.sparkfun.com/w5500-evb-pico.html) | $12.50, "In stock" |

## 5. Software and licences

| Thing | Version on Nov 30, 2026 | Licence | How it enters |
|---|---|---|---|
| GoogleTest | [v1.18.0](https://github.com/google/googletest/releases/tag/v1.18.0) (Aug 10, 2026) | BSD-3-Clause | CMake FetchContent from the tag's zip archive, 1,126,308 bytes, SHA-256 on Nov 30, 2026 `63b9c77751a5b8f492486005f67533fdc58682b67476fcb91650be5958d5195a` (recompute before pinning; GitHub generates these archives) |
| JUnit 5 console launcher | [1.14.5](https://repo1.maven.org/maven2/org/junit/platform/junit-platform-console-standalone/1.14.5/) (3,179,378 bytes), SHA-256 `beab16fb1a3e7d474e5831a9d6411f31c2e6f58b3b3330e4fd6dd84a296211fb` (Maven Central's own file) | EPL-2.0 | `scripts/java_test.sh` downloads to `third_party/`, git-ignored |
| pico-sdk | [2.3.1](https://github.com/raspberrypi/pico-sdk) (Sept 4, 2026) | BSD-3-Clause | cloned outside the repository, M4 |
| FreeRTOS-Kernel | [V11.3.3](https://github.com/FreeRTOS/FreeRTOS-Kernel) (Oct 30, 2026) | MIT | same |
| WIZnet ioLibrary_Driver | [v3.2.0](https://github.com/Wiznet/ioLibrary_Driver) (Mar 27, 2025) | MIT | same; only register access is used |
| WIZnet example ports | [PICO-FREERTOS-C](https://github.com/WIZnet-ioNIC/WIZnet-PICO-FREERTOS-C) Apache-2.0; [PICO-C](https://github.com/WIZnet-ioNIC/WIZnet-PICO-C) MIT | | reference only |
| TinyUSB (inside pico-sdk) | as in the SDK | MIT | USB |
| Arm compiler for the board | Homebrew cask `gcc-arm-embedded` 15.3.rel2 on the Mac; Ubuntu 26.04 packages `gcc-arm-none-eabi` 14.2.rel1 and `libnewlib-arm-none-eabi` 4.6.0 in CI | GPL with exceptions (tool only, `CHECK:`) | not shipped |
| SplitMix64 constants | [text](https://prng.di.unimi.it/splitmix64.c) | public domain | formula in SPEC 6.1 |
| Third-party ITCH books (check O4) | [CppTrader](https://github.com/chronoxor/CppTrader) MIT; [itch-order-book](https://github.com/charles-cooper/itch-order-book) BSD-3-Clause | | run locally after both books are public; never vendored |
| STM32F4 HAL, CMSIS device header | [HAL](https://github.com/STMicroelectronics/stm32f4xx-hal-driver) BSD-3-Clause; [header](https://github.com/STMicroelectronics/cmsis-device-f4) Apache-2.0 | | Nucleo route only, clocks and pins |

Every third-party licence text used by a published binary or image is listed in the README. No third-party source is copied into this repository.

## 6. Recorded values (fill as you go)

| What | Value | Date | Command |
|---|---|---|---|
| SHA-256 of the data file | `b7a56dafeaa8300308e24828b21f5595909b0fff3b5182b5c2f160917f76302f` | 2026-12-01 | `shasum -a 256 data/20191230.BX_ITCH_50.gz` |
| MD5 of the data file | `343ce64e5c0eb20c270ed65ad91bdbe5` | 2026-12-01 | `tools/fetch_data.py --check-only` |
| gzip test | ok, CRC-32 `d22430a2` | 2026-12-01 | `tools/fetch_data.py --check-only` |
| Uncompressed bytes (expected 862946629) | 862946629 | 2026-12-01 | `tools/fetch_data.py --check-only` |
| Ends with the empty record? | no, `end=eof` | 2026-12-01 | `irr_count` prints `end=` |
| Messages | 29,156,757 | 2026-12-01 | `irr_count` |
| Versions on the Mac: cmake, ninja, clang, llvm, java, uv, docker | 4.5.1, 1.13.2, Apple 21.0.0, Homebrew 23.1.5, OpenJDK 21.0.8, 0.13.8, 29.4.0 | 2026-12-01 | `scripts/env_report.sh` |
| Versions in the Linux image: Ubuntu, kernel, gcc, clang, cmake, ninja, java, python | 26.04.1, 6.12.76-linuxkit (arm64), 15.2.0, 21.1.8, 4.2.3, 1.13.2, 21.0.13.1, 3.14.4 | 2026-12-01 | `scripts/linux.sh --versions` |
| Linux machine for timing (optional): processor, kernel, network driver | [X] | | `scripts/env_report.sh` |
| GoogleTest archive SHA-256 | `63b9c77751a5b8f492486005f67533fdc58682b67476fcb91650be5958d5195a` (1,126,308 bytes) | 2026-12-01 | `shasum -a 256` of the fetched archive; CMake checks it on every fetch |
| Cboe's 2019 file | 659,899 bytes, `a4f2495c952fff817f5d6d8b8b28ee940e38a889edf8dcf92646cc05fec960c4` | 2026-12-01 | `shasum -a 256 data/market_history_2019.csv` |

## 7. Storage budget

Estimates, with what was measured on Dec 1, 2026 in the size column.

| Item | Size | Keep? |
|---|---|---|
| Data file, compressed | 0.39 GB | keep |
| Data file, uncompressed | 0.86 GB | never written; always streamed with `gzip -dc` |
| Two hash logs | 233,254,056 bytes each | delete after `cmp` and SHA-256 (`scripts/whole_day.sh` does) |
| Replay stream | 1,107,058,789 bytes for the whole day | written to `data/day.rpl` (git-ignored) while `scripts/whole_day_net.sh` runs, because the sender, the prediction and the check each read it; deleted afterwards |
| Homebrew cmake and ninja | about 0.2 GB (`CHECK:`) | keep |
| Arm toolchain (M4) | about 2 GB (`CHECK:`) | only if the board is built |
| Docker image | 1.86 GB | rebuildable |
| Build trees and fuzz corpus | about 1 GB | rebuildable |
| **Peak** | **about 5 GB without the Arm toolchain, 7 GB with it** | |

Below 8 GiB free, stop and clean before any run.

## 8. What may never be committed or published

- The data file, any slice of it, any message bytes from it. That includes unit-test inputs, fuzz seeds, fuzz corpora and crash files grown from it, screenshots of hex dumps, replay streams, board flash images and network captures of a replay.
- Hash logs (large; their SHA-256 and K are enough).
- Nasdaq's PDFs and Cboe's CSV.
- Serial numbers, MAC addresses, Wi-Fi names, home addresses, e-mail addresses in logs and environment reports.
- Keys, tokens, `.env` files. This project needs none.
- `private/`.

What may be published: code, checksums, counts, hashes K and V, aggregate statistics, latency histograms, our own constructed vectors.

Wording for the data, everywhere: "one historical Nasdaq BX day from Nasdaq's public sample files, replayed with simulated loss". Not "live", not "recorded packets", not "recorded at arrival times".
