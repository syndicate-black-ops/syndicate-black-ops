# The updater of earlier releases (test fixtures)

The updater source of 2.0.0, 2.1.0 and 2.2.1, the Monocypher (Ed25519) and stb_image.h each built with, copied
unchanged from the release tags of this repository (`git show <tag>:<source>`). `tests/updater/run_test.sh` builds
each one with `old_client_test.cpp` and runs it against a release as this tree makes it (install by hand) and one
like 2.3.0 and 2.3.1, which still carried the Ed25519 signature (installs). When the tags are in the checkout,
run_test.sh first checks that every file below still equals its tag's file; without the tags it uses the copies as
they are.

Monocypher: BSD-2-Clause OR CC0-1.0 (`monocypher/LICENCE.md`). stb_image.h: public domain OR MIT (its end).

| File | Tag | Source | sha256 |
|---|---|---|---|
| `v2.0.0/monocypher/LICENCE.md` | v2.0.0 | `external/monocypher/LICENCE.md` | `a5781770269d2516e52ba4863f790c10a16da4089a1e81823aee19ff1e9026b0` |
| `v2.0.0/monocypher/monocypher-ed25519.c` | v2.0.0 | `external/monocypher/monocypher-ed25519.c` | `97d581639dfa72be08a6d57deb7d79b736be001cb416819cab196d22559d242b` |
| `v2.0.0/monocypher/monocypher-ed25519.h` | v2.0.0 | `external/monocypher/monocypher-ed25519.h` | `3a3035181f991a158d0e1c7567258f0bae8ba0f1f23c5512b4a1db1b3c9730ce` |
| `v2.0.0/monocypher/monocypher.c` | v2.0.0 | `external/monocypher/monocypher.c` | `02174117935699d418443c75a558a287deb06ef8cf7c1adced61d9047d2f323d` |
| `v2.0.0/monocypher/monocypher.h` | v2.0.0 | `external/monocypher/monocypher.h` | `fcaf6ed771358bb4f40fba016f6518ae86ec02b1b877d2cc35ad92d3a26fd7b3` |
| `v2.0.0/updater/updater_client.cpp` | v2.0.0 | `src/cl_dll/updater/updater_client.cpp` | `3c86f7e136fa1815e697826e35cc3c34f8f942b4f3ee1d1259fe6788517c3554` |
| `v2.0.0/updater/updater_client.h` | v2.0.0 | `src/cl_dll/updater/updater_client.h` | `ed2fba01cd4069c98e8f97015d1f917ae1c358a62d580d2b015d227069b7c0b7` |
| `v2.0.0/updater/updater_core.cpp` | v2.0.0 | `src/cl_dll/updater/updater_core.cpp` | `91c7c477dfd519c720bc6083c57c1b80b6aceac47705a4e6bcba31316f275e18` |
| `v2.0.0/updater/updater_core.h` | v2.0.0 | `src/cl_dll/updater/updater_core.h` | `e0f735ef4a4029bac4261eb0753500f14a0fff4974e9b33e095d56989fb5851a` |
| `v2.0.0/updater/updater_crypto.cpp` | v2.0.0 | `src/cl_dll/updater/updater_crypto.cpp` | `d94e50e1d346e25805849cd27c7311b9ea08a6b7ec699afc88e18afe649151be` |
| `v2.0.0/updater/updater_crypto.h` | v2.0.0 | `src/cl_dll/updater/updater_crypto.h` | `b9faf70a0b550743dbecbe8521ac87cd8ff4980528ffcdabb7a899f0aef1630f` |
| `v2.0.0/updater/updater_install.cpp` | v2.0.0 | `src/cl_dll/updater/updater_install.cpp` | `4bf53e2170341b6190e27d37d6bd328b389fbc89fb838265e5e26514ddc47d2f` |
| `v2.0.0/updater/updater_install.h` | v2.0.0 | `src/cl_dll/updater/updater_install.h` | `7627a85f658042c27c21a454f63db3f395ec774c81ea4849df0c902a2fb7bfa6` |
| `v2.0.0/updater/updater_json.cpp` | v2.0.0 | `src/cl_dll/updater/updater_json.cpp` | `d96f760330ff1c1c1f7a3a6ae0b7bcbeb263c6230a73036ea89c0956c0eab0bd` |
| `v2.0.0/updater/updater_json.h` | v2.0.0 | `src/cl_dll/updater/updater_json.h` | `51adf88ac7e740a469da4025b43fd44f957c7805c92700d20e2e47f68f6c31c0` |
| `v2.0.0/updater/updater_sha256.cpp` | v2.0.0 | `src/cl_dll/updater/updater_sha256.cpp` | `7c8182af47f7c2e731eefcd3fbd54865c70cac2caa561bc362a77b12a8df3dfb` |
| `v2.0.0/updater/updater_sha256.h` | v2.0.0 | `src/cl_dll/updater/updater_sha256.h` | `a6f6454c5a6d3d3e04d773e6d09f31baf5b17006abe68fea86410fc53bb5fc69` |
| `v2.0.0/vgui2/stb_image.h` | v2.0.0 | `src/cl_dll/vgui2/stb_image.h` | `594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3` |
| `v2.1.0/monocypher/LICENCE.md` | v2.1.0 | `external/monocypher/LICENCE.md` | `a5781770269d2516e52ba4863f790c10a16da4089a1e81823aee19ff1e9026b0` |
| `v2.1.0/monocypher/monocypher-ed25519.c` | v2.1.0 | `external/monocypher/monocypher-ed25519.c` | `97d581639dfa72be08a6d57deb7d79b736be001cb416819cab196d22559d242b` |
| `v2.1.0/monocypher/monocypher-ed25519.h` | v2.1.0 | `external/monocypher/monocypher-ed25519.h` | `3a3035181f991a158d0e1c7567258f0bae8ba0f1f23c5512b4a1db1b3c9730ce` |
| `v2.1.0/monocypher/monocypher.c` | v2.1.0 | `external/monocypher/monocypher.c` | `02174117935699d418443c75a558a287deb06ef8cf7c1adced61d9047d2f323d` |
| `v2.1.0/monocypher/monocypher.h` | v2.1.0 | `external/monocypher/monocypher.h` | `fcaf6ed771358bb4f40fba016f6518ae86ec02b1b877d2cc35ad92d3a26fd7b3` |
| `v2.1.0/updater/updater_client.cpp` | v2.1.0 | `src/cl_dll/updater/updater_client.cpp` | `4531903d28ab9077d83bb2a95220641a39c8f97abfdd5015d8a8f0bd50e0a8ed` |
| `v2.1.0/updater/updater_client.h` | v2.1.0 | `src/cl_dll/updater/updater_client.h` | `587c8c47a86f92d0f78d76e2f5375b822e7a3b6f5e8e35afb5763fe1c3c1b3d6` |
| `v2.1.0/updater/updater_core.cpp` | v2.1.0 | `src/cl_dll/updater/updater_core.cpp` | `91c7c477dfd519c720bc6083c57c1b80b6aceac47705a4e6bcba31316f275e18` |
| `v2.1.0/updater/updater_core.h` | v2.1.0 | `src/cl_dll/updater/updater_core.h` | `e0f735ef4a4029bac4261eb0753500f14a0fff4974e9b33e095d56989fb5851a` |
| `v2.1.0/updater/updater_crypto.cpp` | v2.1.0 | `src/cl_dll/updater/updater_crypto.cpp` | `d94e50e1d346e25805849cd27c7311b9ea08a6b7ec699afc88e18afe649151be` |
| `v2.1.0/updater/updater_crypto.h` | v2.1.0 | `src/cl_dll/updater/updater_crypto.h` | `b9faf70a0b550743dbecbe8521ac87cd8ff4980528ffcdabb7a899f0aef1630f` |
| `v2.1.0/updater/updater_install.cpp` | v2.1.0 | `src/cl_dll/updater/updater_install.cpp` | `4bf53e2170341b6190e27d37d6bd328b389fbc89fb838265e5e26514ddc47d2f` |
| `v2.1.0/updater/updater_install.h` | v2.1.0 | `src/cl_dll/updater/updater_install.h` | `7627a85f658042c27c21a454f63db3f395ec774c81ea4849df0c902a2fb7bfa6` |
| `v2.1.0/updater/updater_json.cpp` | v2.1.0 | `src/cl_dll/updater/updater_json.cpp` | `d96f760330ff1c1c1f7a3a6ae0b7bcbeb263c6230a73036ea89c0956c0eab0bd` |
| `v2.1.0/updater/updater_json.h` | v2.1.0 | `src/cl_dll/updater/updater_json.h` | `51adf88ac7e740a469da4025b43fd44f957c7805c92700d20e2e47f68f6c31c0` |
| `v2.1.0/updater/updater_sha256.cpp` | v2.1.0 | `src/cl_dll/updater/updater_sha256.cpp` | `7c8182af47f7c2e731eefcd3fbd54865c70cac2caa561bc362a77b12a8df3dfb` |
| `v2.1.0/updater/updater_sha256.h` | v2.1.0 | `src/cl_dll/updater/updater_sha256.h` | `a6f6454c5a6d3d3e04d773e6d09f31baf5b17006abe68fea86410fc53bb5fc69` |
| `v2.1.0/vgui2/stb_image.h` | v2.1.0 | `src/cl_dll/vgui2/stb_image.h` | `594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3` |
| `v2.2.1/monocypher/LICENCE.md` | v2.2.1 | `external/monocypher/LICENCE.md` | `a5781770269d2516e52ba4863f790c10a16da4089a1e81823aee19ff1e9026b0` |
| `v2.2.1/monocypher/monocypher-ed25519.c` | v2.2.1 | `external/monocypher/monocypher-ed25519.c` | `97d581639dfa72be08a6d57deb7d79b736be001cb416819cab196d22559d242b` |
| `v2.2.1/monocypher/monocypher-ed25519.h` | v2.2.1 | `external/monocypher/monocypher-ed25519.h` | `3a3035181f991a158d0e1c7567258f0bae8ba0f1f23c5512b4a1db1b3c9730ce` |
| `v2.2.1/monocypher/monocypher.c` | v2.2.1 | `external/monocypher/monocypher.c` | `02174117935699d418443c75a558a287deb06ef8cf7c1adced61d9047d2f323d` |
| `v2.2.1/monocypher/monocypher.h` | v2.2.1 | `external/monocypher/monocypher.h` | `fcaf6ed771358bb4f40fba016f6518ae86ec02b1b877d2cc35ad92d3a26fd7b3` |
| `v2.2.1/updater/updater_client.cpp` | v2.2.1 | `src/cl_dll/updater/updater_client.cpp` | `5ebdf3c352eb5255b41b8e3416e9fd5edfab1227810c7619aac68759b208a97a` |
| `v2.2.1/updater/updater_client.h` | v2.2.1 | `src/cl_dll/updater/updater_client.h` | `84de222e94a39b017c7a729173ba0f44091f3b3fceaf8bf660b688de87c8863d` |
| `v2.2.1/updater/updater_core.cpp` | v2.2.1 | `src/cl_dll/updater/updater_core.cpp` | `3ca3455fb59e92f30cb5a5a1a8daa27c64b3a634ae619a3bebc01ff8e83f167d` |
| `v2.2.1/updater/updater_core.h` | v2.2.1 | `src/cl_dll/updater/updater_core.h` | `c076f4007bcfee35cdbe15e468c9682a23b65d1965eef8e48e923a4c6703860e` |
| `v2.2.1/updater/updater_crypto.cpp` | v2.2.1 | `src/cl_dll/updater/updater_crypto.cpp` | `d94e50e1d346e25805849cd27c7311b9ea08a6b7ec699afc88e18afe649151be` |
| `v2.2.1/updater/updater_crypto.h` | v2.2.1 | `src/cl_dll/updater/updater_crypto.h` | `b9faf70a0b550743dbecbe8521ac87cd8ff4980528ffcdabb7a899f0aef1630f` |
| `v2.2.1/updater/updater_install.cpp` | v2.2.1 | `src/cl_dll/updater/updater_install.cpp` | `4bf53e2170341b6190e27d37d6bd328b389fbc89fb838265e5e26514ddc47d2f` |
| `v2.2.1/updater/updater_install.h` | v2.2.1 | `src/cl_dll/updater/updater_install.h` | `7627a85f658042c27c21a454f63db3f395ec774c81ea4849df0c902a2fb7bfa6` |
| `v2.2.1/updater/updater_json.cpp` | v2.2.1 | `src/cl_dll/updater/updater_json.cpp` | `d96f760330ff1c1c1f7a3a6ae0b7bcbeb263c6230a73036ea89c0956c0eab0bd` |
| `v2.2.1/updater/updater_json.h` | v2.2.1 | `src/cl_dll/updater/updater_json.h` | `51adf88ac7e740a469da4025b43fd44f957c7805c92700d20e2e47f68f6c31c0` |
| `v2.2.1/updater/updater_sha256.cpp` | v2.2.1 | `src/cl_dll/updater/updater_sha256.cpp` | `7c8182af47f7c2e731eefcd3fbd54865c70cac2caa561bc362a77b12a8df3dfb` |
| `v2.2.1/updater/updater_sha256.h` | v2.2.1 | `src/cl_dll/updater/updater_sha256.h` | `a6f6454c5a6d3d3e04d773e6d09f31baf5b17006abe68fea86410fc53bb5fc69` |
| `v2.2.1/vgui2/stb_image.h` | v2.2.1 | `src/cl_dll/vgui2/stb_image.h` | `3ebe1e82230b0a764f18a43ef359a313f380280d1dd413c2b3139237819d903c` |
