# License scope for this source release

The project owner approved GPL-3.0-or-later on 2026-11-16 and stated that this is an independently made personal project. Upstream licenses remain in force independently. Publication has not been authorized.

Project-authored source, build scripts, tests, help and documentation in this directory are licensed under the GNU General Public License, version 3 or (at your option) any later version (SPDX: GPL-3.0-or-later). The complete GPLv3 text is in LICENSE. This program is distributed without warranty; see that license.

The scope includes src/, modules/rubberband/ wrappers, sc/, tests/, CMakeLists.txt, CMakePresets.json and the project's documentation. It does not relicense third-party material or assert ownership of it. This license statement applies to this prepared source release; it does not change the development repository outside this folder.

Exceptions and inherited notices:

| Material | Terms and preserved notice |
|---|---|
| third_party/signalsmith-stretch/ | MIT, original LICENSE.txt |
| third_party/signalsmith-linear/ | MIT, original LICENSE.txt |
| third_party/terrarium/ | MIT, original LICENSE; adaptations identified in source and manifest |
| A16 LowLatencySpectralShift adaptation | GPL-3.0-or-later for project contributions; upstream Juillerat MIT notice in third_party/juillerat-ocean/LICENSE.txt remains applicable |
| A12 test crossing-rule comparison | Upstream MIT notice retained in tests/licenses/terrarium-MIT.txt |
| sc/HelpSource/Audio/PitchShiftSuite/ recordings and arrangements | CC0-1.0; separate from GPL software, original dedications and sources.json retained |
| License documents themselves | Verbatim copies under their own copying permissions |

Complete MIT copyright/permission/disclaimer texts are also collected in NOTICES.md, which is installed with each plugin component. Source revisions and modifications are recorded in third_party/*-sources.json and modules/rubberband/sources.json. Original mathematical implementations cite their sources in the help and docs/algorithms; publisher PDFs and unlicensed reference audio are excluded. Four documented CC0 demonstration recordings are included.

SuperCollider headers and optional Rubber Band are separately obtained GPL dependencies. GPL-2.0-or-later material can be used under GPLv3; preserve the upstream notices and offer the corresponding source when distributing covered binaries. See NOTICES.md and DISTRIBUTION.md. No claim of a proprietary commercial license or patent clearance is made.

## 0.2.0 additions

PeriodSynchronousShift, PitchMarkDetect, TDPSOLAShift, LPPSOLAShift and FDPSOLAShift are project-authored GPL-3.0-or-later code. FDPSOLAShift also uses the existing MIT Signalsmith Linear FFT. No paper PDFs or third-party reference recordings are included.
