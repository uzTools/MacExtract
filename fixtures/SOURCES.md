# Fixture corpus provenance

Fixtures are not committed (copyrighted historical software).
Each line records how to re-fetch one. Use `tools/harvest.py --restore`.

**Not every fixture is an archive.** `ddtf-ddpro411ad1.dd.ad` and
`ddtf-ddpro411ad1.sea.ad` are AppleDouble sidecars holding the RESOURCE
FORK of the two DiskDoubler files that were cut into `.1`/`.2` parts;
`run_segments.py` (DDSEG_SPECIMENS) is what reads them, as the thing a
joined set is graded against. They have no manifest and are not meant to
have one — `make_manifests.py`'s NOT_ARCHIVES says so where a rebuild
would otherwise make two, and DECISIONS.md 2026-09-22 (*the sidecar is
not an archive*) says why. They are the only two that need saying:
sixty other fixtures have no manifest — the six `.1`/`.2` parts,
`derived-SD__Utilities.x`, the three `synth-os9-*`, the six `abk-*`
Apple Backup disks, Diamond's encrypted archive and its set's two disks, The Parer's mixed
library, the forty pieces three splitters cut — and none of them needs a declaration, because `unar`
cannot produce a manifest for any of them anyway. Each is graded by the
suite that owns it (TESTING.md).

**Seven fixtures are a step from their URL.** The three `abk-perfB-*` Apple
Backup disks are files on HFS floppies published as Disk Copy 4.2 images; a
`dc42hfs+<url>#<path>` URL tells `tools/harvest.py --restore` to take that
one file's data fork off the image. `libarchive-zip-mac-metadata.zip`
is libarchive's test file, uuencoded there: `uudecode` it. The two
`mar-wild-*` archives are lzip-compressed there; an `lzip+` URL tells
`tools/harvest.py --restore` to decompress what it fetched. And the Mac OS X
sidecar specimens (`Aqua_Candy_Two.zip`, a Finder zip from a 2006 Macworld
UK disc; `synth-macosx*`) are graded by `tools/run_meta.py` as well as by
the manifests, which cannot state the `-edge` pair at all (DECISIONS.md
2026-10-17, *the sidecars Mac OS X left beside the file*). The `-spot`
pair, Spotlight comments in the sidecars' extended attributes, has no
manifest either and is graded by `tools/run_meta.py` alone (DECISIONS.md
2026-10-18, *the comment Spotlight kept*); no real archive carrying such
a comment was found.

**One fixture was made here and is kept in the cache.**
`sit5v3-stuff520.sit` is the only StuffIt 5 archive whose entries are
version 3: Aladdin's own `stuff` 5.2.0.603 for Linux (2001,
`stuffit-520.603-linux.tar.gz`, sha256 `58993a17…c0730d78e`, Discmaster
file 30804, APC March 2002 CD 1), run in `tools/sandbox.py` on 2026-11-13
as `stuff --name=sit5v3-stuff520.sit "Top file" Folder "Bigger file"`. It
stamps the time it ran, so the bytes cannot be made again; a
`derived:cache:` URL takes them from `~/.cache/macextract/` (DECISIONS.md
2026-11-13, *the version 3 that Linux wrote*).

**Eight fixtures were made here with NufxLib and are kept in the cache.** The
`made-nulib2*.shk` archives are `nulib2 -aer` (LZW/2) and `nulib2 -a0er`
(stored) over one small tree of folders, forks and ProDOS types, and NufxLib's
sample `Launder` re-writing the first in each of the other formats it writes
(SQ, LZW/1, 12- and 16-bit compress, deflate, bzip2), run in `tools/sandbox.py`
on 2026-12-15 by `tests/harness/run_shrinkit.py --make-fixtures`. They carry
the time they were made, so the bytes cannot be made again; a `derived:cache:`
URL takes them from `~/.cache/macextract/` (DECISIONS.md 2026-12-15, *the Apple
II's archive*). The seven real ones are from Asimov's archive, by way of its
mirror at apple2.org.za.

**Nine fixtures were packed here by Diamond 5.6** on System 6.0.8 (Mini vMac,
2026-12-27) from files made for it: this repository's `LICENSE` and the first
bytes of its documents, seeded random bytes, zeros, and Diamond's own
resource fork. The archives hold the time they were made in a folder's Finder
info, and the program is Macintosh Garden's `diamond-5x.sit`; a
`derived:cache:` URL takes them from `~/.cache/macextract/` (DECISIONS.md
2026-12-27, *the archiver that hid its codec*).

**Seventeen files (`made-r3-*`, `made-r5-*`) were packed here by RARLAB's RAR
for Linux**, 3.93 and 6.24 (2026-12-30), in `tools/sandbox.py`, from files
`tools/rar_subjects.py` makes the same each time; the salts and so the encrypted
bytes differ from run to run. The programs are at
`https://www.rarlab.com/rar/rarlinux-3.9.3.tar.gz`, `rarlinux-x64-5.4.0.tar.gz`,
`rarlinux-x64-624.tar.gz` and `rarlinux-x64-711.tar.gz`; a `derived:cache:` URL
takes the archives from `~/.cache/macextract/` (DECISIONS.md 2026-12-30, *RAR 3
to 7 read*).

**Twenty-eight files more hold comments, dates, Finder information, links and
passwords past ASCII** (2026-12-31). RAR
1.40.2 (`http://cd.textfiles.com/nfbfiles/compress/RAR1_402.EXE`), 1.51 and 2.04
(`https://files.mpoli.fi/software/DOS/COMPRESS/RAR204.EXE`) wrote
`made-rar14-*`, `-rar151-notes` and `-rar204-notes` in DOSBox, in the sandbox, a
small resident program typing the files' comments; RAR 3.93, 5.40 and 7.11 the
`made-r3-*`, `-r5-*` and `-r7-*` ones; MacRAR 2.5.1 on Mac OS 9
`made-macrar-fold.rar`, from a folder whose catalog records were set by hand. The
programs and scripts are in `~/.cache/macextract/specimens/rar/r14/`.

**Five fixtures were packed here by The Parer 1.5** on a Macintosh 512K,
System 1.1 (Mini vMac, 2026-12-29) from files `tools/synth_parer.py` makes:
three files, a library of them, and a library with an older-style file
written here between two. The program is Macintosh Garden's
`The_Parer_1.5.sit`; `tools/vmac/parer.py` makes the first four again, and a
`derived:cache:` URL takes them from `~/.cache/macextract/` (DECISIONS.md
2026-12-29, *The Parer*).

**Twenty-nine pieces were cut here from three files made for it** by
Split & Join 1.2.1 on System 6.0.8 (`made-asdg-*`, two of the sets in one size
and one in two) and SplitIt! 2.0 on System 7.0.1 (`made-splitit-*`), Mini vMac,
2026-12-28: seeded random bytes, and this repository's `LICENSE` over and over.
The programs are Macintosh Garden's `asdg-split-join.sit` and `splitit.sit`; a
`derived:cache:` URL takes the pieces from `~/.cache/macextract/` (DECISIONS.md
2026-12-28, *the two splitters*).

**Eleven more were cut by SplitsVille 1.0.1** on System 7.0.1
(`made-splitsville-*`, Mini vMac, 2026-12-29), from four files of the same two
kinds, in pieces of 64,000 bytes: the data forks alone, without the program the
first one carries. `plain` was cut with the reassembler turned off in the
preferences file. The program is inside `derived-SplitsVille_1.0.1__.sit`
(DECISIONS.md 2026-12-29, *the splitter that cannot count*).

| name | sha256 | size | url |
|---|---|---|---|
| 12x24fkey.bin | c90c11f10b1724b679b4db0495f2a8740f7f57c6d7abae3e8dd87dcb1c25c836 | 562 | http://www.nic.funet.fi/pub/mac/fkey/12x24fkey.bin |
| 25thSquare102.cpt | 270c9f7827ccf3fca3dddf5cd6b66e9118fe972196b104e7d9c8692b8d1d53b7 | 79232 | http://www.nic.funet.fi/pub/mac/games/25thSquare102.cpt |
| 3d-terrain-modeling-017.hqx | 0cbcf4293e5ae055fb8ddc0cf14e7316cd1de25010679aaba6763556b099fb21 | 224099 | http://www.nic.funet.fi/index/info-mac/sci/3d-terrain-modeling-017.hqx |
| 3d_windows.sea.bin | 20b67325eac7d8e3943af5c1c1034a86b513d1f717b1dbb348c7ad8f4111ddf5 | 21760 | http://www.nic.funet.fi/pub/mac/extension/3d_windows.sea.bin |
| 4acalc.zip | af4577079f8c07cd50ad4f97ab5553db01cda2b7e490c1411f855d82f993fd73 | 10422 | http://www.nic.funet.fi/pub/msdos/windows/util/4acalc.zip |
| 4alnch11.zip | 8c1706562eeab887a29d76c795dadd893e9f4c0f50ab7be55e7772712ab519dd | 41702 | http://www.nic.funet.fi/pub/msdos/windows/util/4alnch11.zip |
| 606updateinit.bin | 0f3c22b8216966afc30b17659b923b19076e37251371e402aba259864af2cd5d | 887 | http://www.nic.funet.fi/pub/mac/init/606updateinit.bin |
| 800saywhat-301-jp.hqx | 00dfbc3f9405caa2fc46e4a515568c5ec5c5adc9ea0cbecb42f33ffa7bcde9b9 | 123700 | http://www.nic.funet.fi/index/info-mac/info/800saywhat-301-jp.hqx |
| ACInfo_Comm.sit.bin | e6b0745c08f0a10c07634f70533ea6829b32fe61e694dd6eade2ea5e8e75ef8d | 159360 | http://www.nic.funet.fi/pub/mac/comm/ACInfo_Comm.sit.bin |
| Aqua_Candy_Two.zip | b2a13ccd249ea7d0a966016bcf898c3cf2551be13c9f262790be475fc19d454b | 4166883 | https://discmaster.textfiles.com/file/32070/MW_UK_2006_06.iso/New%20icon%20sets/Aqua%20Candy%20Two.zip |
| Compress.1.1.shk | 6126aee19c1cc8147a88110c17b00d54c317ddbe5dcf52d0c90759c9d0676455 | 40764 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/disk_utils/archivers/Compress.1.1.shk |
| IIfxserialswitch.bin | 6180632670c941bf1f5576c0d707b3998f0dd819f2fd2edd2c8210d7e5f98f6b | 3180 | http://www.nic.funet.fi/pub/mac/cdev/IIfxserialswitch.bin |
| MegaIcons.shk | a5f71bd408ac724ca1a0702cd04c926994b40b7db96760a04df69c2eca0d16c5 | 33186 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/gs/os/gsos/icons/MegaIcons.shk |
| MrTs_Paint_Folder.zip | 3dccac5974d2f4289f50c1cc10773a0283ea852705f79506be94874212ed0cc8 | 1019 | https://discmaster.textfiles.com/file/43251/EVN.zip/EVN/Plugins/Mr.Ts_Paint.sea/Mr.T%27s%20Paint.sea/Mr.T%27s%20Paint%20Folder.zip |
| NPWritersKit.zip | 24a95a079c91037a806da458658d49cd58cbf8fa2e69c8403ac5bdeb51b9e6af | 55970 | https://discmaster.textfiles.com/file/11927/ftp.mactech.com.zip/ftp.mactech.com/ftp.mactech.com/netprofessional/writerskit/NPWritersKit.zip |
| PCCTS.tar.gz | 7174d13afe287ff7c6f28affa70b78c3679fa5171fe5a63b051b2cf91efb184a | 63807 | http://www.nic.funet.fi/pub/unix/tools/PCCTS.tar.gz |
| Player-Pro410.sit.bin | 27137daa4cb5984276961f3f636e7c6471945c9431b38a4d5ae41312e649a704 | 196608 | http://www.nic.funet.fi/pub/mac/sound/Player-Pro410.sit.bin |
| SixPack.shk | 6e6dafd6ac5b02c6b7978b5b2bddecff9a19ef4654f9029df5e80116fef9fcd0 | 261976 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/gs/os/gsos/cda_nda_extension/SixPack.shk |
| SyntheticReferences2.0.sea.bin | 7f93b5f8eb2d7fd84bdd70bc9e677914be07e5ad73b423f5e0a92bada1e4ecb1 | 2960000 | http://www.nic.funet.fi/pub/mac/science/SyntheticReferences2.0.sea.bin |
| TV.SHK | 42d4008a4c54b7822729ca13af283af027990b217a506e35f5fa400f36e1ab4d | 4553 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/gs/os/gsos/cda_nda_extension/TV.SHK |
| Ultimate_Copland_1.1.sit.bin | a9f92aa7f9c761144b70e3744593c9c8c628dcdc4e5aec40f103597ea1f36681 | 154624 | http://www.nic.funet.fi/pub/mac/extension/Ultimate_Copland_1.1.sit.bin |
| a2basic-09.hqx | d816141f402065424ee8564a963163abaeea9ae13b5b7ca71d54825b5729bf46 | 209212 | http://www.nic.funet.fi/index/info-mac/cmp/a2basic-09.hqx |
| a2ps.V4.3.tar.Z | 2a5121c2fc9329533b7ba08bb56d1ec18a0e44a3a110932ba8f57c3a159c9147 | 30255 | http://www.nic.funet.fi/pub/unix/tools/a2ps.V4.3.tar.Z |
| abk-perfA-disk1.data | e414e6584a3c06dcf7a0bcc233704f5b243b320cf034245a2e76a46e806e1db0 | 1447936 | https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf/Data%20File%201 |
| abk-perfA-disk5.data | 2a3e737f7978d02b3bd08698f02f90b15357082e26cbaee8494e939868b83687 | 1447936 | https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf/Data%20File%205 |
| abk-perfA-disk6.data | 7d5675b3e3deedf3806cb40acca2792ceeaba994f67c511c8f3f85eff409120a | 1447936 | https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf/Data%20File%206 |
| abk-perfB-disk1.data | ba7423ae343d71089700457ec0939df3edc7715f048b56209931c637bc6af100 | 1447936 | dc42hfs+https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf/Hard%20disk%20copy%201.dsk#:Apple%20Backup%20Data |
| abk-perfB-disk4.data | 8229ddbc92edcc56be61f62808d02cc1a19d3210345a854f50c2d82cc293243a | 1447936 | dc42hfs+https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf/Hard%20disk%20copy%204.dsk#:Apple%20Backup%20Data |
| abk-perfB-disk7.data | ba49195254e623d90e845f39545e4d9b25ce55c9130379198c9fc6877f7dd175 | 1447936 | dc42hfs+https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf/Hard%20disk%20copy%207.dsk#:Apple%20Backup%20Data |
| adobenumbers.sit | 23ab6b58f20071efda4d07cd33be20c513000610a056a0c1c9c6a22bf418dd2b | 9062 | http://www.nic.funet.fi/pub/mac/da/adobenumbers.sit |
| afe-appleworks-msworks.hqx | 85e18bb2ed1774b399244bc8cca6227a005b77f46ccce2ced65f5ed2f27dd558 | 11004 | http://www.nic.funet.fi/index/info-mac/cmp/afe-appleworks-msworks.hqx |
| afe-epsf-translator.hqx | 2f141192c3915771b1b57bf757532d46105f05368e24dd5c76113e973eaa6e45 | 33547 | http://www.nic.funet.fi/index/info-mac/cmp/afe-epsf-translator.hqx |
| afe-mac-to-macbinary.hqx | 68ebbad7ab4428d3c137a09dc90033da1fcfff353a79cd876fe637130848f077 | 12223 | http://www.nic.funet.fi/index/info-mac/cmp/afe-mac-to-macbinary.hqx |
| afe-tiff-translator.hqx | 69245deba30ef403190db7c91ee2ca32775aeacd23369b49473345468191c1a3 | 33372 | http://www.nic.funet.fi/index/info-mac/cmp/afe-tiff-translator.hqx |
| aliasassassin106.sea | 7f11326b908314d5112c6ffdb1d60ef035ec2937915bdfc3bee4b2c2052ab882 | 46592 | http://www.nic.funet.fi/pub/mac/appl/aliasassassin106.sea |
| all-jpeg-10.hqx | f25e564b820b1d0ae62ca4996f218dca3fae7691347a8498f398af6461106487 | 19394 | http://www.nic.funet.fi/index/info-mac/cmp/all-jpeg-10.hqx |
| alpha401.cpt | ede0a233e15a98c79971f96243d326d45d999cbe8aaf0280e499456f50b8e141 | 198912 | http://www.nic.funet.fi/pub/mac/editor/alpha401.cpt |
| altcdef13.sea | 9bec1cb8570a039191d5f8106ff005fffbcc2863f216ba3004c3340d3dc3b02e | 43136 | http://www.nic.funet.fi/pub/mac/cp/altcdef13.sea |
| altwdef.bin | 9e605686b934dbd98f63ba216aeefe7dc0da91e06d067b2ba8dad6c3c70273fc | 31842 | http://www.nic.funet.fi/pub/mac/cdev/altwdef.bin |
| alwaysfract.bin | a37c8ddad42c8e76e44ecb265875fafb64a06c72aeffde76ca9086cfc125f887 | 1423 | http://www.nic.funet.fi/pub/mac/init/alwaysfract.bin |
| alysis-disk-expander-12.hqx | 0556786ab17a4d18aed6cb268455281f05ff965d6186bf4e7038395e0cef6dd8 | 62549 | http://www.nic.funet.fi/index/info-mac/cmp/alysis-disk-expander-12.hqx |
| aminet-lha_68k.lha | b1e9ce416a84c4e2b53c70fd51d434df09eb11fe110014d86c0bea76147d1899 | 167691 | https://aminet.net/util/arc/lha_68k.lha |
| anim8.bin | af7b060e31c327fce0a0e4de6535a3c178d88be563352027ebb62f2105aa3786 | 29698 | http://www.nic.funet.fi/pub/mac/appl/anim8.bin |
| apollo06b1.sea | 6ef8dcdd2f8d0663502eb6d7ee19e2f28fac42bc8320b71e9ca5c65d5e922e74 | 72192 | http://www.nic.funet.fi/pub/mac/extension/apollo06b1.sea |
| appdisk161.cpt | d6f2493fbcdc7b6c6fd53fe4ec8f5e6aef40efc8d35d078470a86f344f9f4c36 | 24576 | http://www.nic.funet.fi/pub/mac/diskutil/appdisk161.cpt |
| appl-windows.hqx | 3ebbc1f23bb1cab7215df80a78c59b622a4fe4099d17e6c019e86fd9cb5c65da | 49224 | http://www.nic.funet.fi/index/info-mac/gui/appl-windows.hqx |
| apple-56k-internal-modem-scripts.hqx | fba674e9c50ba78556e53569184911b3d3ff2f034f4b53c8d0fad3225daf62dc | 21544 | http://www.nic.funet.fi/index/info-mac/comm/apple-56k-internal-modem-scripts.hqx |
| apple-art.hqx | b997468857402a74ef6aaef508bbd1db67ffc4b02e0f48b96722815ff46e8bd6 | 198339 | http://www.nic.funet.fi/index/info-mac/art/apple-art.hqx |
| appledraw51.cpt | 70ae6b677233144d2cef680f5b6d4540407ef81c13b204c52e9a3f4c7ab68501 | 91372 | http://www.nic.funet.fi/pub/mac/da/appledraw51.cpt |
| applejam.cpt | c595f6c984c6e92de0c7678011602e3683fadc4f3b7872dec197f7c5ab459982 | 43776 | http://www.nic.funet.fi/pub/mac/comm/applejam.cpt |
| arc2pak1.pak | ab24d2b79298784c3b4c1d21eae71976385006eb5d7f1f950b14ff68c613df54 | 4986 | http://cd.textfiles.com/carousel/ATARI/ARC2PAK1.PAK |
| arcplus712.zip | 671fac68b1ddf79f25bff4e48a4c6dd58cb35d483d99eb8a2c08c0341b71acdf | 335774 | http://cd.textfiles.com/svplatinum/CDR31/ARC712.ZIP |
| ascbeep.sit | 1873c9fdd955cdda0c1ffa397278fad1df1174378f6ce636e1171c2c388d0628 | 16971 | http://www.nic.funet.fi/pub/mac/sound/ascbeep.sit |
| ascii-converter.hqx | d301500fe97dbbace805833b611cb9ffcd79d32959ebf7a4aa2da5a3a7ed1050 | 157931 | http://www.nic.funet.fi/index/info-mac/disk/ascii-converter.hqx |
| atview.sit | 7ef01e43ef6588ec31b8bf369b6695e90bc6acf41905262cad1cd9d8bf33e978 | 9912 | http://www.nic.funet.fi/pub/mac/da/atview.sit |
| auditor.sit | 6460940b507768302cdf039a2c5ca5c7600c4944750f46c223bcbd3216bae48c | 21004 | http://www.nic.funet.fi/pub/mac/util/auditor.sit |
| autho-rize-2.hqx | d165caa515f62b144311284d2a43d3eb11d7b02e805697084cd6e5ea66cdae8c | 247051 | http://www.nic.funet.fi/index/info-mac/data/autho-rize-2.hqx |
| auto-bin-10.hqx | 72c35a9e55bf3ae876baf606faa3e315f7fd578b1b6eda0b2a46a75b2d5ebdfe | 24539 | http://www.nic.funet.fi/index/info-mac/cmp/auto-bin-10.hqx |
| automenus50.cpt | 7e98613c3415639c85a20cdca9cc1b2e7e59891f565490f17262fa49c2780bde | 16000 | http://www.nic.funet.fi/pub/mac/cp/automenus50.cpt |
| autosqueeze.sit | d04a9b711b3bdbd0e18fde0d1373898fa3c07de8561e9ae195f12165ae9a7da6 | 65792 | http://www.nic.funet.fi/pub/mac/arcers/autosqueeze.sit |
| back-slide-12-jv.hqx | 9d478b310d02871cf7271705f0cd8f3ba45e1de25c63dfde00afb78efc172a90 | 117679 | http://www.nic.funet.fi/index/info-mac/game/back-slide-12-jv.hqx |
| bad.bin | f6c481b57d69fc112f0596dc686a62b2d9601d3224c6b0ea8ff38e1ba41d31ea | 11136 | http://www.nic.funet.fi/pub/mac/init/bad.bin |
| ballistik-544-de.hqx | 83c76b0a15a3e626ab6652e19cf264c765308893b3c7d15192316b35d3707f8c | 230896 | http://www.nic.funet.fi/index/info-mac/sci/ballistik-544-de.hqx |
| basetobase10.sit | 1445f11419dde1a7ee51cad5bd6ebff6ba9008ad7139b2a1b58d05c0d8266fd4 | 15576 | http://www.nic.funet.fi/pub/mac/da/basetobase10.sit |
| beaver085.sit | 8161a159f13eab378413496d306011f48384afc060991517bf69a6a9a2b3c455 | 186658 | http://www.nic.funet.fi/pub/mac/comm/beaver085.sit |
| berkeley-packet-monitor-10.hqx | 5bbe9787c1eab5fccb5562bec4ec795018acab5d2597d799860900ca7c8451d9 | 178537 | http://www.nic.funet.fi/index/info-mac/comm/berkeley-packet-monitor-10.hqx |
| binhex-50.hqx | 4b83a448b3c56f0f216d74ed4819e1d340b0e46cf95ce561a468f5075746b3a5 | 24206 | http://www.nic.funet.fi/index/info-mac/cmp/binhex-50.hqx |
| binhqx-102.hqx | c633f8e60a769fb5f9baf4d73a180fb2935e23762c5c24859603d9bdb1ef57d0 | 33857 | http://www.nic.funet.fi/index/info-mac/cmp/binhqx-102.hqx |
| binhqx102.sit | 10015a9fbcc3c0ef039316be5767b436c8a4379c512917c110d18df0c22820ed | 32256 | http://www.nic.funet.fi/pub/mac/da/binhqx102.sit |
| biplane2share.cpt | af236af8a8822d48d1895b93acd262ad0912ab378c56471dc6383298bb457634 | 107008 | http://www.nic.funet.fi/pub/mac/util/biplane2share.cpt |
| bitmap11.sit.bin | cf9947aec10a6def1563a3e5d0eb14b331335d9eece1a9fc11033407a584989c | 125696 | http://www.nic.funet.fi/pub/mac/source/bitmap11.sit.bin |
| blackbox15.sit | 2653a93eeb575c316263596df6922182c9aeca36fa56652abc038e83f4eb9081 | 56077 | http://www.nic.funet.fi/pub/mac/init/blackbox15.sit |
| blackouts.sit | 18e48fd61dbe6a0e44b652ccc0f1f97871706a51bc0193c0fb7eb1ff11b025f8 | 47102 | http://www.nic.funet.fi/pub/mac/appl/blackouts.sit |
| blue-invasion-2001.hqx | 5bc8579e67c33b59ee828f4aa047f73165d1c6f26e96430fde4d1bb06cad67ab | 21164 | http://www.nic.funet.fi/index/info-mac/gui/blue-invasion-2001.hqx |
| boogers-152.hqx | 31c80d93767575924aee33dc826cba957c9aee15f4e5bd47b1bc6f77c099ebf9 | 192847 | http://www.nic.funet.fi/index/info-mac/game/boogers-152.hqx |
| boomerang202.cpt | 2aa1895dc7687577f0c7bfe14b85e6668879b1acb87032c7d7c277c38eeefc80 | 48384 | http://www.nic.funet.fi/pub/mac/cdev/boomerang202.cpt |
| boot-editor-104.hqx | c83db5d48e77086c5d1dd8fbf05ed35b9e50905ad7fd5cfa734a88f699cda643 | 64878 | http://www.nic.funet.fi/index/info-mac/disk/boot-editor-104.hqx |
| bootblocker.sit | 8854dc5bfdd8bfd6bb311d16c4ed3bdb76dae7acb8ea7119071739315f6ea130 | 28160 | http://www.nic.funet.fi/pub/mac/cp/bootblocker.sit |
| boottime.cpt | 68acf05d6d20477781f14ec4190f3d4a535ab0cb9690b1cf092dad9663fcba96 | 6656 | http://www.nic.funet.fi/pub/mac/init/boottime.cpt |
| bot10.cpt | 666a64980251aab5135db9cb054c1cc2ea607a95d9337643e5b8b3551294b51e | 241664 | http://www.nic.funet.fi/pub/mac/games/bot10.cpt |
| botdocs.cpt | 5bce782fc78252424442b632775fbc48418006e50ff63ccf525b9405dfcb5ecf | 99584 | http://www.nic.funet.fi/pub/mac/games/botdocs.cpt |
| bpanel.bin | 7f3548d6eb0ba865204047b062c4d69561cad1e3ac92eb4b9ffac0798218e543 | 11904 | http://www.nic.funet.fi/pub/mac/cdev/bpanel.bin |
| broadcastv20.bin | f54611b7685cc121f443783b9de40c0184fac14c2bc62c9118f29229a86fb37c | 36352 | http://www.nic.funet.fi/pub/mac/comm/broadcastv20.bin |
| business-card-importer.hqx | 1d5fb366cc2e19c6abbcb77955e60078c8d126155292286fa2112cb2afb67d58 | 161461 | http://www.nic.funet.fi/index/info-mac/cmp/business-card-importer.hqx |
| cal.sit | 0f7688111c132f9864d4a6fedd62d33977752b71adbe3b9e232ddb3513d91c05 | 50333 | http://www.nic.funet.fi/pub/mac/da/cal.sit |
| cc-converter-13.hqx | 18dd0effcb5767acf71683f88d89be1f528317ae336e57e213094a8b07d6373c | 128540 | http://www.nic.funet.fi/index/info-mac/cmp/cc-converter-13.hqx |
| cetoolbox.sea | 7de8eb1d4a4d328010c326c813fad8aa34fbc6f7529a0da6cb1f1994e766c5c2 | 44928 | http://www.nic.funet.fi/pub/mac/init/cetoolbox.sea |
| chello.bin | 840bf87a8d27420d8f81ebbc096c35fc6142bda22302f2efc316821624be3d56 | 92032 | http://www.nic.funet.fi/pub/mac/games/chello.bin |
| chiron-24.hqx | b16efe355022ee55639df11c41ef99ba8690a0bce506f87be760b79a540f74c6 | 179266 | http://www.nic.funet.fi/index/info-mac/info/chiron-24.hqx |
| chooser_20.sit | 2c62f51cbe665a1ff620d2cb139e9f7f197432937aaafe743f872e9e7851a132 | 47360 | http://www.nic.funet.fi/pub/mac/da/chooser+20.sit |
| chooseruser11.sit | 2c09e34a98e1a3038ee39ae7582ba0350a50110ad864dcd7f8e7e438936b0a47 | 21560 | http://www.nic.funet.fi/pub/mac/cdev/chooseruser11.sit |
| cico-10.hqx | 5e5a131e61f10830bf87fc8711348ce220f2f04bb02042af2bdca8bffa4a53c5 | 10535 | http://www.nic.funet.fi/index/info-mac/cmp/cico-10.hqx |
| cipher-10-hc.hqx | 9cfb1d4b75608e1c979dc09b4ba343e4a9d6d1ea673a89b8d530a7187f324470 | 29425 | http://www.nic.funet.fi/index/info-mac/cmp/cipher-10-hc.hqx |
| clickshow.cpt | b4983847aa9a22c2be00a1a0d0b3a1e8187f76cebbecb4feb50f40b8b7df6ad6 | 8064 | http://www.nic.funet.fi/pub/mac/cdev/clickshow.cpt |
| clientda.sit | ee5fd6ac5e3783f2a2fee8e6ee216116d34ded7f68a2d356c06e0c9841d39f9b | 18481 | http://www.nic.funet.fi/pub/mac/da/clientda.sit |
| clipboardmagician064.sit | 5d616d957b1478cf36ea8dcfe70bea17d4b5cac84b79dd96243ec6fbebc7cccd | 134272 | http://www.nic.funet.fi/pub/mac/da/clipboardmagician064.sit |
| clock.sea | 6a7d3d4009638597bbb48021f914cb7cafadda39a3f25e81f8bf02adc3222644 | 27264 | http://www.nic.funet.fi/pub/mac/appl/clock.sea |
| clutter.sit | 121fbf065c74698b473bf5e6002b9f98dddced34e36cca8d5f0c5e2ee56a8e0d | 6207 | http://www.nic.funet.fi/pub/mac/da/clutter.sit |
| co-dec-105.hqx | 2760c712f39397ce0d270d4832c62140577504772b90c49b2c49eb597b417006 | 74496 | http://www.nic.funet.fi/index/info-mac/cmp/co-dec-105.hqx |
| code-programs.hqx | 5a5bd35c672498a9f7799a738f862b8a8de03dd1776f8f5c745ffd701595093b | 82993 | http://www.nic.funet.fi/index/info-mac/cmp/code-programs.hqx |
| colorpix.sit | 52d67318a65b5ebf9722e8e851e508b5d7d8e0b36d705fa544099bd70f4720e5 | 7125 | http://www.nic.funet.fi/pub/mac/fkey/colorpix.sit |
| comit14.sit | c969999debde048c127d5d21b7832e9cdddde160694b9d7acdedb687e4b42846 | 205056 | http://www.nic.funet.fi/pub/mac/comm/comit14.sit |
| commentfkey.sit | ed03f183d3e234674805472a1afc64e2d9de002f2a040d615090d5ed590ee36f | 14397 | http://www.nic.funet.fi/pub/mac/fkey/commentfkey.sit |
| compact-pro-134.bin | 82898a6200a2d35bfa004e70892268c7c133be7f6e581c4617d5fc364ffb9cbe | 124544 | http://www.nic.funet.fi/pub/mac/arcers/compact-pro-134.bin |
| compact-pro-151-de.hqx | 5b32f06e163d2d78afe1652aec6216455daf36f4f5ff6704e8a1f767d55f494d | 231927 | http://www.nic.funet.fi/index/info-mac/cmp/compact-pro-151-de.hqx |
| compact-pro-151-fr.hqx | eaa85959aadfeb7a52de0670537b90dfd87456951a43c398d538a9ec5993690c | 245390 | http://www.nic.funet.fi/index/info-mac/cmp/compact-pro-151-fr.hqx |
| compact-pro-151-jp.hqx | 1894fe138c7beb577114e46bb815fec65833ca26e8675cb876030f0a8faa1941 | 232392 | http://www.nic.funet.fi/index/info-mac/cmp/compact-pro-151-jp.hqx |
| compact-pro-151.hqx | 9aa6b8e7a81a81b846b20d4e2e336e06c1c6b8936fb8d66b1ce61be71b04f26e | 230310 | http://www.nic.funet.fi/index/info-mac/cmp/compact-pro-151.hqx |
| computer-terms-hc.hqx | bd323a0ffdf2fd3ad675b4cf3cbdb24bdb102f41221bdae2c75570fbb0595c71 | 31284 | http://www.nic.funet.fi/index/info-mac/info/computer-terms-hc.hqx |
| continuum103.sit | c4e555fe3f3ec5d0e1ee5c05fedbc093c2b38408ea696bb6916f13fdfefdcf02 | 137613 | http://www.nic.funet.fi/pub/mac/games/continuum103.sit |
| convert-celtic-fonts-14.hqx | 0c4a3ba2dd91d27b29081d09ed160b9d614519c2770548858edbd7610916c2f7 | 17670 | http://www.nic.funet.fi/index/info-mac/info/convert-celtic-fonts-14.hqx |
| cool-tools-101.hqx | c9e41245a15cf196f8b03ff287c752e0eab7b99df8b2e48dc566ff31cc90bbda | 297154 | http://www.nic.funet.fi/index/info-mac/gui/cool-tools-101.hqx |
| corner.sit | 0d21c9672df474defc7ff903fb1f57465a2f0a33b6600411fbcf3dcfd73efaf4 | 5888 | http://www.nic.funet.fi/pub/mac/init/corner.sit |
| country-song-generator-101.hqx | dbe70412da75750343e0f03fcd015327d5574779248b0e87fcccea458ca081e4 | 172313 | http://www.nic.funet.fi/index/info-mac/app/country-song-generator-101.hqx |
| cpt-expand-10.hqx | 9672277128ca92ffc1bd724676dc7d00e277b86691319733c3105216d8816fcb | 31858 | http://www.nic.funet.fi/index/info-mac/cmp/cpt-expand-10.hqx |
| cptexpand100.sea | c34d8b03ab63aa33857ce73f19a9de719f129064d6618a37eb014e10b0502b28 | 23296 | http://www.nic.funet.fi/pub/mac/arcers/cptexpand100.sea |
| crashsaver.sit | 53066db92ad692630e101c4ead466a7ef2487ce9bf3012a48e6a6ead4a0ac914 | 2530 | http://www.nic.funet.fi/pub/mac/init/crashsaver.sit |
| crlf-120.hqx | b73c2797e675f8ada198d2ea5c2406267f760d8273d06aa377a5a2a5b36bb344 | 30212 | http://www.nic.funet.fi/index/info-mac/cmp/crlf-120.hqx |
| crumble10.bin | bb0b9440356dfaee3714c381a49b283a80e12e61d43ccc8b36eaef065c76c283 | 3240 | http://www.nic.funet.fi/pub/mac/source/crumble10.bin |
| crypt-04.hqx | 9e0885b5e6d4bd986647bd5d728d7a776060a6815dc675cb2c37cb35c1e14a99 | 38895 | http://www.nic.funet.fi/index/info-mac/cmp/crypt-04.hqx |
| cubist11.cpt | f1e4ebec5902746d336f1d785cfac475c19f939d49dc4d357613148e24f5f1ab | 9984 | http://www.nic.funet.fi/pub/mac/appl/cubist11.cpt |
| cursoranimator.sit | 3d3e916208c8a4266bc74ec3cf5e695250cce23c1492b739fa443ae2af7eabc7 | 112512 | http://www.nic.funet.fi/pub/mac/cdev/cursoranimator.sit |
| d.code.bxy | 248541db1313abef4936ac7c1093475225629e416acd924331401800ee8c7ed9 | 89984 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/programming/basic/d.code.bxy |
| data-converter-13.hqx | 05f4cc6470c209c8a739712af791281aea57efaca1a6273bb3a4de724d5ebd9f | 53005 | http://www.nic.funet.fi/index/info-mac/cmp/data-converter-13.hqx |
| data-parser-41-hc.hqx | c1dd2a17794ebaf62d5a4fbd0798589351c2b92b2b1efa3bfcd341f6502f5649 | 47918 | http://www.nic.funet.fi/index/info-mac/cmp/data-parser-41-hc.hqx |
| dd-expand-40.hqx | 5485390004eff5861ca665de401f12dd8dfa3e9b8ff591a983c8a108be761f7c | 181395 | http://www.nic.funet.fi/index/info-mac/cmp/dd-expand-40.hqx |
| dd37-IACUtilities-A4.lib.dd | f193396675b0fd32445f6bd4c1d45a625ddb1a3a0de4d98b0ce899e807d6ff7c | 1356 | derived:hfsvol:diskdoubler/dd37.hfv:r:Programmers Only:Sample IAC ƒ:IAC Utilities (A4).Lib |
| dd8-hermes-docs.dd | c5add1291d15a65af4d25ff1bea926f27a492dd8814d3c63fc6a0ad8bdf4348f | 84141 | https://discmaster.textfiles.com/file/1963/BBS%20in%20a%20Box%20-%20Macintosh%20-%20Volume%20IV%20%28January%201992%29%20%28BBS%20in%20a%20Box%29.iso/Files/Tele/H/Hermes%20Docs%20v1.7/Hermes%20Docs%20v1.7 |
| dd8-list-of-all-files.dd | bb56686b0d9dced3ef94873dfb8aa57db989dba203a10524a951193bac28c205 | 88100 | https://discmaster.textfiles.com/file/46524/no%20label%20-%206cs2t49o.img/Macademic%E2%84%A2%204.0/Macademic%20Indexes/%2AList%20Of%20All%20Files |
| ddarchive.sit | bf34e9cdeca5162d07eaa937ea22a6e7f61e612e5d1058f87c107d657fef2087 | 35822 | http://www.nic.funet.fi/pub/mac/arcers/ddarchive.sit |
| ddexpand301.bin | 1857fcd6ac8895d1f010244e7bca64d69c4c40208cd259c0d1a4595148c43831 | 82560 | http://www.nic.funet.fi/pub/mac/arcers/ddexpand301.bin |
| ddtf-dd377ad-Test_Image | b926788a71822fbb121ceb181580523bbd22adeb1e7d4aea6aaa6c8aaeec8ca1 | 1408 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/Test%20Image |
| ddtf-dd377ad-Test_Text | cd2eacdcb316523a7f9fdfb9ab67184e2c092057430b34ced9c78a10bc8d6f2d | 311 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/Test%20Text |
| ddtf-dd377ad-testfile.PICT | 6f4d58346bbada6037fbf54f93b85c668a6db2ac000919daeb79111eea1f2a3c | 6964 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/testfile.PICT |
| ddtf-dd377ad-testfile.TIF | fb913d2d9a542567c64022357fd93d43ea5342f0727dc5a9ef62c9b9866fc0b4 | 6264 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/testfile.TIF |
| ddtf-dd377ad-testfile.jpg | 974840b6a1bcf573278c93d6f775a871b386dcbf6a6263e8a5fc8fd6b7067a60 | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/testfile.jpg |
| ddtf-dd377ad-testfile.png | 54652ba61bedb436a32172aa36a9dad4006c0cf07499b4eb49c68b7ac4aa3701 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/testfile.png |
| ddtf-dd377ad-testfile.txt | d5ee1e24fc8a24dfff33a32e83ac2767ca69cce18432dc2eeed3af557bd6ac9d | 312 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad/testfile.txt |
| ddtf-dd377ad.dd | 7ec065a1848670753038b0521b5b9c57b9eef91463b3eac335591b66fba78920 | 16848 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad.dd |
| ddtf-dd377ad.dd.1 | c611cacaf326c89d3a473aa602ee8fc982667f3724794a2d0c4c40d115c18e3e | 12288 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad.dd.1 |
| ddtf-dd377ad.dd.1.hqx | 5133a660ab796c4cf50b189c1c9002d36a56695c976ffdd8f30db896e3b03f31 | 15497 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad.dd.1.hqx |
| ddtf-dd377ad.dd.2 | 777d5c37413e66264d69c66be677d6bec178c97867f13485118c2d47d10bc24a | 4748 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad.dd.2 |
| ddtf-dd377ad.dd.2.hqx | 36a9b10e5d6531c4f95efe7b995c40d3905729d1096c413aea074cc58455d8de | 6256 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad.dd.2.hqx |
| ddtf-dd377ad.dd.hqx | 18a790832ee91b0ac6f4501c7be8b994198dece6b47129792a8fc5d8696b7c5e | 21490 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ad.dd.hqx |
| ddtf-dd377ads-Test_Image | efb3d4951f229a8d491aa0bd296fd8771ae212095dcb6b980128a5d691fd8d5b | 1336 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/Test%20Image |
| ddtf-dd377ads-Test_Text | 0ebf9c2828807f6d2ac7ed47bdcb93cf0a96013575706d40c4dfa883b1c672ec | 307 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/Test%20Text |
| ddtf-dd377ads-testfile.PICT | b6f80826260d4d0ed9ea7e56bef502537bce0110cf38c0e37cfd9781dd46af86 | 6376 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/testfile.PICT |
| ddtf-dd377ads-testfile.TIF | 3058d4eb65c3dbbcf31f21ad9c3f3535454d262a6ac0bfba63cab491746b62f4 | 5700 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/testfile.TIF |
| ddtf-dd377ads-testfile.jpg | 39d8a738fa3e4ed13c4ef721b0ae42f4e307d56de2b9d6314a68c38a2b6356cc | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/testfile.jpg |
| ddtf-dd377ads-testfile.png | 726f2bc561aa863fb5af195cef06863921df701d9c55b1ab318e3e975e769225 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/testfile.png |
| ddtf-dd377ads-testfile.txt | 591ac6b51636485aa7a17f20b7cbee5c2fde63d387fd86e9a8b7e80c207c0d71 | 308 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads/testfile.txt |
| ddtf-dd377ads.dd | d041e28b0be73ecc6789e9196e056328f74f9a13cdf5a00941afa309f162e6f4 | 15616 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads.dd |
| ddtf-dd377ads.dd.hqx | 744d92385eac2affa87ba75f0d428f8f2eb28e694649f72d719f75c91341eecd | 19816 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ads.dd.hqx |
| ddtf-dd377dda-Test_Image | 1280346a99b9b0e0ec7b4a9af42b07dd003ab0951d058582357fc80c495cddfc | 701 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/Test%20Image |
| ddtf-dd377dda-Test_Text | 0a4c301c66df46b1d6597836e617dba829a592cc36b45cf5f9376ce6c16fe9f0 | 263 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/Test%20Text |
| ddtf-dd377dda-testfile.PICT | 5ed59c141f05b09db8a16a2611636314d717476c5606e99bc1d5e5dbd078bbf8 | 2460 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/testfile.PICT |
| ddtf-dd377dda-testfile.TIF | 0f927de7e392e6630afd99387f0736625472df7545e6e32db22aff306c5585c2 | 1903 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/testfile.TIF |
| ddtf-dd377dda-testfile.jpg | 28abebbad0fa91da5634f754b21aff9ab0623cccd25d383e6522e21c41d676ae | 366 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/testfile.jpg |
| ddtf-dd377dda-testfile.png | 3ea1d0cdc3a3db9acc3223cdec69cbcc54f8f9d3d0ac524b4cb4fb2c8d6d7b14 | 250 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/testfile.png |
| ddtf-dd377dda-testfile.txt | 3140dc04865f43e724d65298171cfc4bf61918624774dee610306ffc7f5e1764 | 264 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda/testfile.txt |
| ddtf-dd377dda.dd | d446e03761bc289aefdf992e14009719b6376db259e10763021071bc54107328 | 7153 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda.dd |
| ddtf-dd377dda.dd.hqx | 2f8881ea85633e624e347256d8e7398a4843c5818e3b0b5be86e338a7d014d91 | 8543 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.dda.dd.hqx |
| ddtf-dd377ddb-Test_Image | 104d25b32d063ce7c42a701628ff75526251a62d1b07a97c6b5520fca33ba574 | 628 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/Test%20Image |
| ddtf-dd377ddb-Test_Text | f81d2c794200ff3d416b455087d666c1bc0174f455cfb94422c1442e5f0f8d4b | 379 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/Test%20Text |
| ddtf-dd377ddb-testfile.PICT | 6c2765c34add37f1f89ce35111e71c04eff7a5af9a038f3482c6fabb1e9fa14a | 2223 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/testfile.PICT |
| ddtf-dd377ddb-testfile.TIF | 846694d8410947e571f4b6d4e4b535728625d83d251027a6dad9aa067b5be784 | 1641 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/testfile.TIF |
| ddtf-dd377ddb-testfile.jpg | f610507f2e92f60d5f0733f9d08afefdf9f2ad0e95b7330d1d314396ee546243 | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/testfile.jpg |
| ddtf-dd377ddb-testfile.png | 28d4f6d2ce55ef393b3a8efd6036736c8720ed9260b3cc05d48e2c67c4c6b37f | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/testfile.png |
| ddtf-dd377ddb-testfile.txt | 5676a0723df1f072fbc34f57992630f1a1b117836041846f5497f8323e72e0a8 | 382 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb/testfile.txt |
| ddtf-dd377ddb.dd | bf55eb5083703b55c5166c65a7ca403de1fdcea355eae497e7ed4580a0710a15 | 6842 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb.dd |
| ddtf-dd377ddb.dd.hqx | f8d40fd7a5ec9077515f2209db117c7903f335da18b16cf3a675cf96c45e5501 | 6941 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.dd377.ddb.dd.hqx |
| ddtf-ddpro411ad1-Test_Image | bbbb4665a02102a2f9cb487513f8c1caa4930b7dc5bf9a2d1f8c1a495f6baea8 | 1408 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/Test%20Image |
| ddtf-ddpro411ad1-Test_Text | 9572cf7a5b709401ebd42aa9c9c853d44dda8355f9b824b4d33c00c534cf64f0 | 311 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/Test%20Text |
| ddtf-ddpro411ad1-prompt.sea | 237b9afce3547d38a075cda7a5c59dc0194a8dd0ca227c61ef474b6f0d47eb57 | 15918 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.prompt.sea |
| ddtf-ddpro411ad1-prompt.sea.hqx | cc0a71a4614e501eaceaa9ac545eb8cbdb294ef1ab59fb1ed055277e0e114fdb | 39595 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.prompt.sea.hqx |
| ddtf-ddpro411ad1-testfile.PICT | 82a7884f1f9c5d8980177cd3a0c3199c42f8a57168605f957b7af1d845778d39 | 6964 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/testfile.PICT |
| ddtf-ddpro411ad1-testfile.TIF | d8d06e1d8a3755b79620fd550e99b979b7ed4f9c6724a53dc59a3b0da4d8f837 | 6264 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/testfile.TIF |
| ddtf-ddpro411ad1-testfile.jpg | ca4776440f7994b03ffde7bcc8ba0fa5a87602b1c1ab380f8ad9f23e4108036a | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/testfile.jpg |
| ddtf-ddpro411ad1-testfile.png | cf1ab86a8e15c33033e7c6daa0b6fcba25b5d6dd9f2ae0b45b9ffd8b54c52af7 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/testfile.png |
| ddtf-ddpro411ad1-testfile.txt | 580ceb15da218ab2284bdf498c066b53f0ffda5356381da6451504fb6e0597ae | 312 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1/testfile.txt |
| ddtf-ddpro411ad1.dd | 237b9afce3547d38a075cda7a5c59dc0194a8dd0ca227c61ef474b6f0d47eb57 | 15918 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.dd |
| ddtf-ddpro411ad1.dd.1 | b8ed6ffae203de1a36bbd463b4edd568f2e8172907be8bb58d02151ca7292a99 | 12288 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.dd.1 |
| ddtf-ddpro411ad1.dd.1.hqx | c4dbdbc24cce92e61bf5b814e3e3b2f3cd5d810a92bda46a32515ec43d3a2807 | 16136 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.dd.1.hqx |
| ddtf-ddpro411ad1.dd.2 | 2cc5a0dac047ae7a4b474e33902e459a556659410913f29da63753369730a2cf | 4160 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.dd.2 |
| ddtf-ddpro411ad1.dd.2.hqx | 6c917312c098f60562058d8914b4ad866e14ed764e7b358af7df35faf4cf28b7 | 5253 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.dd.2.hqx |
| ddtf-ddpro411ad1.dd.ad | 23ac72452ca9add84bc309569d2a43c2a0a4f4711a6efc6baaf8c98af2392af0 | 424 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/._sources.ddpro411.ad1.dd |
| ddtf-ddpro411ad1.dd.hqx | df34c0d5d49b9e4a39b574d6dbbff5cd402729483144163326a57d503a62258c | 21124 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.dd.hqx |
| ddtf-ddpro411ad1.sea | 237b9afce3547d38a075cda7a5c59dc0194a8dd0ca227c61ef474b6f0d47eb57 | 15918 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.sea |
| ddtf-ddpro411ad1.sea.1 | ba53ada214cae5b56b632abda1281a54a726ee39ad62408682c47f1cde51e4cd | 20480 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.sea.1 |
| ddtf-ddpro411ad1.sea.1.hqx | 522e6d2697d0a6fbbaeebca6caa67be32f62f6568f211789970f3272f0ce8312 | 26802 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.sea.1.hqx |
| ddtf-ddpro411ad1.sea.2 | 329ad428fbdb3ffeebacb54b70249865c34730b14ca286e3339302c84edefb67 | 9754 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.sea.2 |
| ddtf-ddpro411ad1.sea.2.hqx | c27695429ca3c32ace5fa798e60a4bb7ddcecc0c121c9313a9005d7dcae0d3ae | 13018 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.sea.2.hqx |
| ddtf-ddpro411ad1.sea.ad | e639b3e432af7f91fe0f274a2b9e1646554d634ef39ff68f43e9ce7a1fafa721 | 14210 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/._sources.ddpro411.ad1.sea |
| ddtf-ddpro411ad1.sea.hqx | 2fb36ea99d23e186c84e4e3aa0dd0400313c4c0cde181bb7746034bedbc74538 | 39552 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad1.sea.hqx |
| ddtf-ddpro411ad2-Test_Image | 218e6fc77421cc00040008d769ceaab7407ae94d8db7c4e9bc81a50f3b4e93a2 | 1336 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/Test%20Image |
| ddtf-ddpro411ad2-Test_Text | ca3ad27bac1c65ff8b8d61159c6126b6983e4f5c79661c6eda3f978010bb36a3 | 307 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/Test%20Text |
| ddtf-ddpro411ad2-prompt.sea | ca08aaab6b5f0ba1df02802732205728fd74abbeb938b0a80b8aa50392d84d37 | 14686 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2.prompt.sea |
| ddtf-ddpro411ad2-prompt.sea.hqx | 2c503590c290b730abbb0f11e94dbfefbf8fc0b61e9c5b298a2a981ab4dde978 | 37922 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2.prompt.sea.hqx |
| ddtf-ddpro411ad2-testfile.PICT | d67efac508cb35a21a10d3684ba49e6d407c303416db625c96dd59ddf192c9d2 | 6376 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/testfile.PICT |
| ddtf-ddpro411ad2-testfile.TIF | 2c390d7813b3cba0a357e5d741a85c7d132b0fddf23678b6852f1f891489cd89 | 5700 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/testfile.TIF |
| ddtf-ddpro411ad2-testfile.jpg | ca4776440f7994b03ffde7bcc8ba0fa5a87602b1c1ab380f8ad9f23e4108036a | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/testfile.jpg |
| ddtf-ddpro411ad2-testfile.png | cf1ab86a8e15c33033e7c6daa0b6fcba25b5d6dd9f2ae0b45b9ffd8b54c52af7 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/testfile.png |
| ddtf-ddpro411ad2-testfile.txt | bede02268a8e2acb71f56b0b84a77c40c175757aad86f3c0571a4de04a98a86b | 308 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2/testfile.txt |
| ddtf-ddpro411ad2.dd | ca08aaab6b5f0ba1df02802732205728fd74abbeb938b0a80b8aa50392d84d37 | 14686 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2.dd |
| ddtf-ddpro411ad2.dd.hqx | 0a37346f1e169bfa8d472955a8f419a0240502775c7ca3e3c3417c816f4a9673 | 19451 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2.dd.hqx |
| ddtf-ddpro411ad2.sea | ca08aaab6b5f0ba1df02802732205728fd74abbeb938b0a80b8aa50392d84d37 | 14686 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2.sea |
| ddtf-ddpro411ad2.sea.hqx | e6a79a199eebc2a366aead757c1048936957a89a5e9852332a2648784c929b30 | 37881 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.ad2.sea.hqx |
| ddtf-ddpro411dd1-Test_Image | f2aed86ad0f13518bb6c4cf8dc055488eef89917c125820234e14704f3f3ace3 | 446 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/Test%20Image |
| ddtf-ddpro411dd1-Test_Text | 5918253083f1e237b2cf163599913caeee35e6f33b8fe23de6a1421c2a3ae301 | 292 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/Test%20Text |
| ddtf-ddpro411dd1-prompt.sea | 4c3c12a2349d16842d48ce13ef2f4a63dc0975f191afc9d09745e174be8a6699 | 5193 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1.prompt.sea |
| ddtf-ddpro411dd1-prompt.sea.hqx | 8c9a57c208b0b978c572b2e0410410cbf2e78618f2eaa3ddb2e4266911c7e547 | 24925 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1.prompt.sea.hqx |
| ddtf-ddpro411dd1-testfile.PICT | ace1688e7d9872013559d4881bf5897e14f681cf57ad77728c9cf8ea70a9186f | 2093 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/testfile.PICT |
| ddtf-ddpro411dd1-testfile.TIF | 703804ddb9be155abf0a5df71ff0bdb5c5db61270accdafe0cca4ed6ceeee791 | 1410 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/testfile.TIF |
| ddtf-ddpro411dd1-testfile.jpg | ca4776440f7994b03ffde7bcc8ba0fa5a87602b1c1ab380f8ad9f23e4108036a | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/testfile.jpg |
| ddtf-ddpro411dd1-testfile.png | cf1ab86a8e15c33033e7c6daa0b6fcba25b5d6dd9f2ae0b45b9ffd8b54c52af7 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/testfile.png |
| ddtf-ddpro411dd1-testfile.txt | 6ab9a87c1db0329687b85df9f6b40cd9ec8331a3068d965226a1131203a47bee | 293 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1/testfile.txt |
| ddtf-ddpro411dd1.dd | 4c3c12a2349d16842d48ce13ef2f4a63dc0975f191afc9d09745e174be8a6699 | 5193 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1.dd |
| ddtf-ddpro411dd1.dd.hqx | 3342d531176c4128aac5740e14ed69119222671ea73c6dcdde062db9e5f29474 | 6454 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1.dd.hqx |
| ddtf-ddpro411dd1.sea | 4c3c12a2349d16842d48ce13ef2f4a63dc0975f191afc9d09745e174be8a6699 | 5193 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1.sea |
| ddtf-ddpro411dd1.sea.hqx | bd2b0bdae073073aa6509765c2e55e4e6188e5dcd3b9359b8ea07d5ff54246a0 | 24883 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd1.sea.hqx |
| ddtf-ddpro411dd2-Test_Image | 848ebcbaeba22eeb9216b47ef8860de2f293e1f5236409238ca8e3fb153a33c6 | 446 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/Test%20Image |
| ddtf-ddpro411dd2-Test_Text | e1d3547fe4077e9b67f49b471e3a876a711a1bc8965211e664efdecc4808c73d | 291 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/Test%20Text |
| ddtf-ddpro411dd2-prompt.sea | 3a9e1b25fd63451ef13b0a5fa0ceb92433a4c39d9b6a0fe389e8998620c44daa | 4854 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2.prompt.sea |
| ddtf-ddpro411dd2-prompt.sea.hqx | 3779108671f25c76f972a7b55269513242105c3769839c9e51cbf09dc1c2a23d | 24511 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2.prompt.sea.hqx |
| ddtf-ddpro411dd2-testfile.PICT | 910e282f60e717b6c122b80c23235a7289ed0dcf948ffe2e99d5cf7f2b6e8a69 | 1777 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/testfile.PICT |
| ddtf-ddpro411dd2-testfile.TIF | 342ae828ed8d277437e19f8ceeda550ee859bbcb6a0fe329b488b8423468611b | 1389 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/testfile.TIF |
| ddtf-ddpro411dd2-testfile.jpg | ca4776440f7994b03ffde7bcc8ba0fa5a87602b1c1ab380f8ad9f23e4108036a | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/testfile.jpg |
| ddtf-ddpro411dd2-testfile.png | cf1ab86a8e15c33033e7c6daa0b6fcba25b5d6dd9f2ae0b45b9ffd8b54c52af7 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/testfile.png |
| ddtf-ddpro411dd2-testfile.txt | 5e864114f1c53945bb589b2b9a787b464e3cd98c83373c333cab9cfdd0623ee5 | 292 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2/testfile.txt |
| ddtf-ddpro411dd2.dd | 3a9e1b25fd63451ef13b0a5fa0ceb92433a4c39d9b6a0fe389e8998620c44daa | 4854 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2.dd |
| ddtf-ddpro411dd2.dd.hqx | 9713b9cf6c1f0761c4baa29ed626b4d07713825aa013cc051c2049c3aff3cf96 | 6040 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2.dd.hqx |
| ddtf-ddpro411dd2.sea | 3a9e1b25fd63451ef13b0a5fa0ceb92433a4c39d9b6a0fe389e8998620c44daa | 4854 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2.sea |
| ddtf-ddpro411dd2.sea.hqx | f428aebb064646197ef7a24c9b606d5f7f1993d078925bb94c4cdff0f36b4889 | 24468 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd2.sea.hqx |
| ddtf-ddpro411dd3-Test_Image | 04ad2c5ca6306f801c74de96f88a26efaa94076a817bad232d8e94c71b4fd2f0 | 445 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/Test%20Image |
| ddtf-ddpro411dd3-Test_Text | 7b36e00ffb5cd5194fc7e074bba7c2cedd5c3041e5d7721e92d90f24859bca3a | 291 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/Test%20Text |
| ddtf-ddpro411dd3-prompt.sea | 02d3f3315b970acdcb8ff7e5b8b504f655e979f56c789972ca26372d5fdc5096 | 4779 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3.prompt.sea |
| ddtf-ddpro411dd3-prompt.sea.hqx | d5b535ed18d4458e4bff6e4b013d469c7488f604e16957a3d224fc27fead22ff | 24402 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3.prompt.sea.hqx |
| ddtf-ddpro411dd3-testfile.PICT | 45ba9407288e1e7ac735710379c66e07f3f0579a3b1f0bb5670822739a5a263a | 1743 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/testfile.PICT |
| ddtf-ddpro411dd3-testfile.TIF | 4c0511b99ddd48641e2efa20d31a75a7b2b1324497feaf144b5fe661b0de1556 | 1349 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/testfile.TIF |
| ddtf-ddpro411dd3-testfile.jpg | ca4776440f7994b03ffde7bcc8ba0fa5a87602b1c1ab380f8ad9f23e4108036a | 388 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/testfile.jpg |
| ddtf-ddpro411dd3-testfile.png | cf1ab86a8e15c33033e7c6daa0b6fcba25b5d6dd9f2ae0b45b9ffd8b54c52af7 | 255 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/testfile.png |
| ddtf-ddpro411dd3-testfile.txt | 9cc89e5666d763e45063822eb33ff68166dcaa68a33277a663ff933bf63661a8 | 292 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3/testfile.txt |
| ddtf-ddpro411dd3.dd | 02d3f3315b970acdcb8ff7e5b8b504f655e979f56c789972ca26372d5fdc5096 | 4779 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3.dd |
| ddtf-ddpro411dd3.dd.hqx | 432821dae086762f8ce70dc051f86e1b5c01296145fd6e866e5196d92513f532 | 5931 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3.dd.hqx |
| ddtf-ddpro411dd3.sea | 0d8703665bd1255b9a16a1f61d45fa532321ae3fd80f3b919e1ebe44ab1610cb | 4779 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3.sea |
| ddtf-ddpro411dd3.sea.hqx | 85a48d08c10d36a2e7ef796bc8c5a98df28b471dcc20beb77c8a02e7844c7a0a | 24370 | https://raw.githubusercontent.com/ssokolow/diskdoubler-test-files/c40c7dab3538231d64f59aceb953e64daf7984ef/build/sources.ddpro411.dd3.sea.hqx |
| de-arj.hqx | 660e1ba7ef963a15a3fd2cfdfd1629a20fa88c5b820a49d53408bd45d49f0424 | 20897 | http://www.nic.funet.fi/index/info-mac/cmp/de-arj.hqx |
| decode-da-code-15.hqx | 6e536a25c5ddf2b8e7c29da5a0482c7db6bcd1c8da4b02632f7040ca1b6a0da0 | 154418 | http://www.nic.funet.fi/index/info-mac/cmp/decode-da-code-15.hqx |
| dehqx-201.hqx | 68223463c1f9f92e7f9825063cce41fe75c9cc143729a1adea2faa5fed778903 | 38830 | http://www.nic.funet.fi/index/info-mac/cmp/dehqx-201.hqx |
| deletedesktop.cpt | edef6f8a0813ecccbc618622d73bf42031d0e5cd18bbf585111ad9baa688a6b0 | 4608 | http://www.nic.funet.fi/pub/mac/extension/deletedesktop.cpt |
| delta-image-09b8.hqx | 070b5a463da56417df91f5f3ff4f27838b350a5342eb0310ec39382946f78f30 | 34222 | http://www.nic.funet.fi/index/info-mac/cmp/delta-image-09b8.hqx |
| deluxeconv.sit | 86bd2b3595f8f9b6522aba2ca2257b30ded593b3b061a9c21d5e4d4297eb3dda | 40214 | http://www.nic.funet.fi/pub/mac/arcers/deluxeconv.sit |
| derived-020_Simulator.sit | c191286d63f2b7a672e4bbc3bcdf1ba92b1d581b72823588fc8a62046f0c2080 | 13415 | derived:unar-nr:simulator020_01e.sit |
| derived-3D_Terrain_Modeling_0.1.7.sit | e5a1529de71e9f14e724ebd75136aec24276ac04b8e18194734c609c7bbb5d83 | 164711 | derived:unar-nr:3d-terrain-modeling-017.hqx |
| derived-3d_windows.sea | e42bdad41407625cf3324f43d29ac473007f2dc206b5cfa974e31a92139f7b37 | 8395 | derived:unar-nr:3d_windows.sea.bin |
| derived-800saywhat301j.sit | d3788d31eb57ea17cc0a218fbc2167f50be59f536bd899d97334363a9fcf8f7f | 91648 | derived:unar-nr:800saywhat-301-jp.hqx |
| derived-ACInfo_Comm.sit | e142c1131f3d5c0a63d58a3cf91be090e143cf4488d78d01a6461d8024ae0e08 | 158830 | derived:unar-nr:ACInfo_Comm.sit.bin |
| derived-ARCDOS.arc | 509046cef7240b17c2aa1ceb211a91a081cea002e7ac4b0f6bf2c71cd6480c30 | 110023 | derived:arcplus:arcplus712.zip:ARCDOS.ARC |
| derived-ASCbeep.sit | 41d971d935998f2b8fa7a489bc4fc5df00a7992fba8377d8e49b49b4edc4b1a9 | 16843 | derived:unar-nr:ascbeep.sit |
| derived-AT_View.sit | 5846254c591f2119655690591d881fd0ddd9d26d9979cdbe788c43082a1934f0 | 9784 | derived:unar-nr:atview.sit |
| derived-AdobeNumbers.sit | 213630e36fd8373f00de3027d102ee3b02e1d7f92de466ccb08b3c4a46931ea3 | 8934 | derived:unar-nr:adobenumbers.sit |
| derived-Alias-Assassin-1.0.6.sea | bb4a1ce83a5f5d91ffd9c177a8a5475dafb382e62e19cf350290716deacc10a5 | 33204 | derived:unar-nr:aliasassassin106.sea |
| derived-All_JPEG1.0fat.sit | 3d6287d0d9f83914a9fe2eeb2c3407a643dc9241a9abf43503e3b10e7261233f | 13302 | derived:unar-nr:all-jpeg-10.hqx |
| derived-AltCDEF_v1.3.sea | c5e9e24fb6886b3a757576767ef791e1cb1539b34cee867875dbbfa4e3279954 | 29752 | derived:unar-nr:altcdef13.sea |
| derived-Apollo_0.6b1.cpt | 0c57c7a14d7ff2d1b07d4b2cd5843ab1fd2093f786364a75a1e9b124cf76b4d3 | 58809 | derived:unar-nr:apollo06b1.sea |
| derived-AppDisk_1.6.1__.cpt | 73e38eed53ae4b1b0d6155ac801f1334d7dccf1c34ed4962ed94a8c44305ab8f | 24433 | derived:unar-nr:appdisk161.cpt |
| derived-ApplWindows.sit | 7023debc334a3812cd173aef669f0dce2515b0e4f85b93a5a08b3f416a99b8c3 | 35472 | derived:unar-nr:appl-windows.hqx |
| derived-Apple_56K_int._modem_script.sit | 5b2c71996613fdce516216242748ccdadf7b0ecd26799be94d1f2ec0541dce75 | 15254 | derived:unar-nr:apple-56k-internal-modem-scripts.hqx |
| derived-Apple_Jam.cpt | d5b20caebea1880d4157858e650d6006121e46486412365cf680d510e55c1400 | 43545 | derived:unar-nr:applejam.cpt |
| derived-AsciiConverter.sit | 5312a7b1729d5ac3a5eda821782281608da0bb1111818e588fd244e0f4f5eb21 | 115051 | derived:unar-nr:ascii-converter.hqx |
| derived-Auditor.sit | 9f81b711ea950fe0295cac39877fd735e68f437f899bf3f5235838683a1f07a8 | 20876 | derived:unar-nr:auditor.sit |
| derived-AuthoRize_2.0.sit | d051838fb78dd9874289312f92557814f9320260bad1600f58ce738fce2e53fa | 181621 | derived:unar-nr:autho-rize-2.hqx |
| derived-AutoMenus5.0.cpt | 82946512cbfd75c8264752ed12c65188e331ce38c5726f94a24a17db22b0e82f | 15819 | derived:unar-nr:automenus50.cpt |
| derived-AutoSqueeze.sit | 1cf1247ed19063d84d213467524fbbf861dbd868482cc1a4ab5b8a8584436e6c | 65601 | derived:unar-nr:autosqueeze.sit |
| derived-B-Panel | 49992c4b798f2d1a268053f9343989215a8b393a363f31c93981348d78fa5b53 | 11705 | derived:unar-nr:bpanel.bin |
| derived-BCI_1.0.sit | 865190468893a31e03eb39c080197bee436beda8073e32c293f810cbde19d2a9 | 118143 | derived:unar-nr:business-card-importer.hqx |
| derived-Ballistik__german___.sit | 878f33a375cee4ec8dc212b0f3b377ff1bb0a1777afd7cc8827d238edfea7c0d | 169093 | derived:unar-nr:ballistik-544-de.hqx |
| derived-BaseToBase_1.0.SIT | f7253e280cdf69cff0f0f29dfc939a48341f929af7c453f3821a81f949708499 | 15448 | derived:unar-nr:basetobase10.sit |
| derived-Berkeley_Packet_Monitor.sit | f1e2a31287fe93be113eacd220f3ceb93a33e4a1b952b9e783820885ad176a8c | 131923 | derived:unar-nr:berkeley-packet-monitor-10.hqx |
| derived-BiPlane__2_Share.cpt | 057f6ff55e5e0acfd1a131540ec4bdcfc4d87c036a7f6f25a76eb81e638c0d1a | 106873 | derived:unar-nr:biplane2share.cpt |
| derived-BinHex_5.0.sea | e7305afd1ad19d0261526ac6ddb6194927d34d6f2d534a6d59c2e143cfd4f2e1 | 5007 | derived:unar-nr:binhex-50.hqx |
| derived-BinHqx102.sit | 636b0d1bb537b9a6c0195e1ed420cb6fe89a9b8c2cb26b878e6baac257a048ab | 32055 | derived:unar-nr:binhqx102.sit |
| derived-BinHqx_DA_1.02.cpt | 92cf45aaece130741ae84da5a9fe367643ae699415560b4cd9c874b37a833ad5 | 23924 | derived:unar-nr:binhqx-102.hqx |
| derived-BitMap11.sit | 9f882fc9d5d195a0454b8c375a66a5ef24cc072d2381e08018d5c022da90264e | 125096 | derived:unar-nr:bitmap11.sit.bin |
| derived-Black_Box_1.5.Sit | 18f2175de3845b71b0a1893ff0c188f02bbe4f42024d5d2bc3524a2f9dcb0d3a | 55949 | derived:unar-nr:blackbox15.sit |
| derived-Blackouts.sit | 8ea1bf900836435731fbea3e5b7339e12d19f627fb65505d22c03c20a6c5e8d5 | 46974 | derived:unar-nr:blackouts.sit |
| derived-Blue_Invasion_2001_Folder.sit | 22a5e0aab49f89657f895c96e1e1fd6e49ab030202809daf9f85b35e8e250b4c | 14761 | derived:unar-nr:blue-invasion-2001.hqx |
| derived-BootTime.cpt | 427e2b266af86e4d74790bb1cd913b7440c5fa5e5a11789a0929cae0e14517af | 6457 | derived:unar-nr:boottime.cpt |
| derived-Boot_Editor_1.0.4__.sit | 399cc671fdc180a794c7a41e437c23c298a9af92f0daf9a1d2a6816a2d9e03f3 | 47669 | derived:unar-nr:boot-editor-104.hqx |
| derived-Bootblocker.sit | c4b7542c736d1c2ae22d445d41f188900a11db73e45041d169d550457498a710 | 27577 | derived:unar-nr:bootblocker.sit |
| derived-CC_Converter_1.3.sit | 18e2c9b441116b9608643f51b74dfd142385306a4eaccd46a47dfcf4ef2e0ea4 | 94229 | derived:unar-nr:cc-converter-13.hqx |
| derived-CEtoolbox.sea | 1c964f9187c560defaefccdd0ec9cdf26d489ba20a6142d75b560be9b72e439e | 31617 | derived:unar-nr:cetoolbox.sea |
| derived-CRLF-120-sit | 29861b601255b60dccebfdbb1fd71a3160fa5659341aa64beb3f688fd2b7b28a | 20935 | derived:unar-nr:crlf-120.hqx |
| derived-Cal.sit | dc36fb48cd392d63c0311f0015e08d910368da5fab62cc94cf1cdc54f08cd628 | 50205 | derived:unar-nr:cal.sit |
| derived-Chiron_v2.4_Release__.sit | 097830aeb4a00713cb150cf6f1dc0795dacd66e5904bac460101318495bbf4ae | 130365 | derived:unar-nr:chiron-24.hqx |
| derived-ChooserUser_1.1.sit | 6d5a273d04806cda9f2e2c3e87053d017121c7d3cb599c5872673c25fc1f30af | 21432 | derived:unar-nr:chooseruser11.sit |
| derived-Chooser_2.0.sit | ad3ac2fa144c55c87f2cf047f86b4bae0c3ba9b80a6bf70d95dc0c7bbee6e69d | 47212 | derived:unar-nr:chooser_20.sit |
| derived-Cico_1.0__.sit | a93607989c322ae4a4d5ecf1e24211a8821d91a0442afb5da41d5bb664680c54 | 7702 | derived:unar-nr:cico-10.hqx |
| derived-Cipher10.sit | 4fffd4623ccef5c944a012c2fe88f54dea5477fe7e2dfc133e5abd1cb607d541 | 20840 | derived:unar-nr:cipher-10-hc.hqx |
| derived-ClickShow.cpt | a072b5412cd1fae0d97d07611424411e50a7a73b6c6e8b4feb7bc0711fae193e | 7831 | derived:unar-nr:clickshow.cpt |
| derived-Client_DA.sit | 360d7848eec570f2777897bb1d9552b45f837aa1e9574833eef61771cd9e7041 | 18353 | derived:unar-nr:clientda.sit |
| derived-Clock.sea | 1e5e5261c359b8c07d30070b9d9b7442cfc57ab42774fdfb2e7ab0cd66c1a770 | 13699 | derived:unar-nr:clock.sea |
| derived-Clutter.sit | 1c21fff97e82a6563c0b5da0ed6358d34b9c3935b862418c020731a22dcaf1b6 | 6079 | derived:unar-nr:clutter.sit |
| derived-CoDec105.sea | de5ea05507eb101bc6d654a4369500c00ae12703f51dfc4cfb34bce99f6f0efa | 36477 | derived:unar-nr:co-dec-105.hqx |
| derived-Code_Programs.sit | 957cd26c22e61ef51426b6808eca9b0bc00e7ce07d942e4806b7068392e4b12b | 60666 | derived:unar-nr:code-programs.hqx |
| derived-ColorPix.sit | 59c5af8e1f606e1761a7683b582fe3dba6628015d975a162decf5c8ee5dc39a3 | 6997 | derived:unar-nr:colorpix.sit |
| derived-ComIT14.sit | f6e6e67251c9f0ef9a7af89af0a4a9117c9a64c32193be3a0a1d5b661f5112b6 | 204926 | derived:unar-nr:comit14.sit |
| derived-CommentFKEY.sit | 929837294b8f30978dbcc8315cd7ef67f192647c07e85008f97fe44149b205b0 | 14269 | derived:unar-nr:commentfkey.sit |
| derived-Compact_Pro_Package | 10705c82196a2f7b1056aa83e09fea369be7ca67f288fc762643878dd894b592 | 111719 | derived:unar-nr:compact-pro-134.bin |
| derived-Compact_Pro_Package__English_ | 864c15f18a4a775b1ad6b99b73e062ef8a936a95950a62adf1d8ab97a197cf56 | 155935 | derived:unar-nr:compact-pro-151.hqx |
| derived-Compact_Pro_Package__French_ | d2e24fed5b6d986009c08305a1f075026edbe2aefab19b002fa6f756a08865ff | 166805 | derived:unar-nr:compact-pro-151-fr.hqx |
| derived-Compact_Pro_Package__German_ | 7adf78991a97f5e8ffbbb42934c3fab243f73261fcc53937e01cff3fbda681da | 156901 | derived:unar-nr:compact-pro-151-de.hqx |
| derived-Compact_Pro_Package__Japanese_ | 02cabd108437a21c7838316033da5557e563db8cf31e8d3d8a14b58bedef9632 | 157368 | derived:unar-nr:compact-pro-151-jp.hqx |
| derived-Computer_Terms.sit | 2be9f92b83b1a2e5ae64416c1a0fbfc16f6e7394a4044f6fda7973c157f8d919 | 22503 | derived:unar-nr:computer-terms-hc.hqx |
| derived-Continuum1.03.sit | dcee1caed9261f4ce1b79d93b6507f6dffd077e3e8df824b196bda1ad8263bb4 | 137485 | derived:unar-nr:continuum103.sit |
| derived-Convert_Celtic_Fonts_1.4.sit | d61458acc026aa9f1460d34b7847a0d8373733a89b426c2cbfab72fbccce5138 | 12406 | derived:unar-nr:convert-celtic-fonts-14.hqx |
| derived-Cool_Tools__.sit | 868faea3776b84abddc51660032f179238b673f8b6be4722d088543a5563f5fc | 217507 | derived:unar-nr:cool-tools-101.hqx |
| derived-Corner.sit | 5005538e8894828048366914542766cb7957c1faa5736fc8116d070b4a07f147 | 5707 | derived:unar-nr:corner.sit |
| derived-CptExpand_1.00.SEA | 67762a0b248efab189ed6a49bc633c6a6b6215a4f67342eb3e5b2f7401b32535 | 9886 | derived:unar-nr:cpt-expand-10.hqx |
| derived-CptExpand_1.00.sea | 67762a0b248efab189ed6a49bc633c6a6b6215a4f67342eb3e5b2f7401b32535 | 9886 | derived:unar-nr:cptexpand100.sea |
| derived-Crypt-04.sit | 5f6284f5c909a47fd09f87cc3a24545c35b79f4ad691815fae2a55941ce7b34f | 27832 | derived:unar-nr:crypt-04.hqx |
| derived-Cubist.cpt | 660abc7784310dcf66045de429546954c5f563f0c04a4e92a58c1aec7d4723e8 | 9773 | derived:unar-nr:cubist11.cpt |
| derived-CursorAnimator.sit | d8ecbf7e3c950c4e3cf9856a5550b4f2c204ba033e350e3b0ab0bef1947ee356 | 112384 | derived:unar-nr:cursoranimator.sit |
| derived-DDArchive.sit | fa729630c531798ce278849ea72aefb7a3d2ad57e4602e221a489103721e8ade | 35408 | derived:unar-nr:ddarchive.sit |
| derived-DDT.sit | c4518481765c98f4fba81b4bdadac4e033b90a28089202c508c31dbc28d13874 | 3642 | derived:unar-nr:dragondicetoo.sit |
| derived-DD_Expand.sea | 400153442550e009da1033e0c6f69142a7936a769fd912066c9621fa068f771a | 123399 | derived:unar-nr:dd-expand-40.hqx |
| derived-DEF.sit | 0e69441f46a94986766bcddf3be5b93a23e038020f2d2dad9dc7b426b954bba8 | 12573 | derived:unar-nr:desktopexpressfix.sit |
| derived-DFaultD_2.2.sit | 143cbdddf6e75eb36fd2d2d129c67a5066feaf3f91fad42291334ee4f922dde6 | 42753 | derived:unar-nr:dfaultd22.sit |
| derived-DL111.sit | da18648dc10756bbc4f1e66f524586c08cc9a24ead4faebdac1af5ea06b3ad4d | 85144 | derived:unar-nr:down-line-111.hqx |
| derived-DSKDUP.sit | 050206aca439e8909c8e06c562d6a36b9440bd7998c57b05292cfa0446853207 | 14049 | derived:unar-nr:disdup_154.sit |
| derived-DandStoQIF2.sea | 936e6d8715776addb0870bedf3b35e811cf2b94f8e31f3feb6c41cb69b4d58a1 | 30562 | derived:unar-nr:ds-to-qif-converter.hqx |
| derived-DataConverter__.sit | 835e81b51023be4dffe503c6234888663ccb93809005f85677b0af375213d578 | 38727 | derived:unar-nr:data-converter-13.hqx |
| derived-Data_Parser_4.1.sea | 802707468917e501c6eb92aff6c29d709721db3ebc9fc8e3b34365f57f19fb05 | 21191 | derived:unar-nr:data-parser-41-hc.hqx |
| derived-DeArj.sit | d72dc35f24f467312ab8085032d50df78190a66cc063f9860768aad6b04a79de | 14776 | derived:unar-nr:de-arj.hqx |
| derived-DeHQX-201.sit | c0d79cf7547b79c2f40caf46b31a5c2934d3a94ad463b4cc9d5637343750180a | 27868 | derived:unar-nr:dehqx-201.hqx |
| derived-DeSEA_1.0.sit | 3ec517accb7a8552ba62c9a8ba5743e18c8532a519918d27d46868a074dccf49 | 16401 | derived:unar-nr:desea10.sit |
| derived-DeSEA_1.5.sit | 22a3131841c0f00658fc1352a05d2bac65e31464a05f812f1f156712941f31a1 | 22969 | derived:unar-nr:desea-15.hqx |
| derived-Decode_da_Code_1.5.sit | 58a2aac7af4c3aaa85a9f17513b418d044b55731cf59141e017d813654842c4a | 111565 | derived:unar-nr:decode-da-code-15.hqx |
| derived-DeleteDesktop.cpt | a7fe929bb42faf105c41804a1f3763512621da1f4e2a45ca140299a1b69520e7 | 4366 | derived:unar-nr:deletedesktop.cpt |
| derived-Delta_Image_0.9b8.sit | 9421259a55ceaf24a0c7026aca25684297ffae3b91bb55a9b25afd51235b7185 | 24993 | derived:unar-nr:delta-image-09b8.hqx |
| derived-DeluxeConv.sit | 02a16f7a6006909d63372c2dbe120f68ada510dd425a2002bc50152a38f23e5c | 40086 | derived:unar-nr:deluxeconv.sit |
| derived-DeskZap1.31.cpt | b2df668f049015c0d63f89547b164611a0d5b215dedb4e85b058e460c4452416 | 24484 | derived:unar-nr:deskzap131.cpt |
| derived-Diamond_4.2.sit | 274f09393bbbbfcf2507378dd6e95250dc652f25a8e448ff15180cf550923feb | 25356 | derived:unar-nr:diamond42demo.sit |
| derived-Diddle.sit | 01745d45bdb0858aa970946cf33cd0aa5dd4cad226faefbec5a5ce2d81f5599e | 7274 | derived:unar-nr:diddle.sit |
| derived-DigSim_2.8.cpt | 5410bccef281b4b95c31e5fc15735423224126a819499bea403b3d36179cc5a7 | 30607 | derived:unar-nr:digsim28.cpt |
| derived-DigSim_RAM_Circuit.cpt | 61f3fbe26433a570cc0f96b93770900105ca05dae77b73e8f0fba300648acf95 | 4397 | derived:unar-nr:digsimramcircuit.cpt |
| derived-DiskFit_2.0df.sit | b9f79f94549fab89744133304333b557800716127947d206a94d92162ec92bb3 | 208763 | derived:unar-nr:diskfit20df.sit |
| derived-DocSaver__.sit.1 | a65b64534194cb9a49e4c81c4203b8c2ed5337d8e172198732ebb754a2724ce4 | 8645 | derived:unar-nr:doc-saver-10.hqx |
| derived-DocumentMakerStack.sit | 8bb5cf7e9b216ae7e956e35da23221fe8a9c9409bdc19d07fffe23ca8f672ec1 | 51534 | derived:unar-nr:document-maker-stack.hqx |
| derived-Domino_v1.4.sit | ce98273f691d383e8eede9945d74c7be05f4c2ffc68f1df64bdf0c4181b4e660 | 161906 | derived:unar-nr:domino-14.hqx |
| derived-Downer.sit | 530de031940bd516ae46a3a1121bf524b8b4ed5bb95c4c2de19b53a2216461d5 | 4224 | derived:unar-nr:downer.hqx |
| derived-DropCheck.sit | 6148433c243bc8385fd6cc7600fdc355257cc5b388ab7c975b3385510a05f125 | 124186 | derived:unar-nr:dropcheck.sit |
| derived-Drop_Text_1.5__.sit | acd5f09abb1c0347747071740b985f1323877268d4e4588d32e6c39c99e5d923 | 23865 | derived:unar-nr:drop-text-15.hqx |
| derived-EPSF_AFE.sit | 15bf33eac575b377e160fafc71b9423149b70f3ccf5006fcb6a8c1772ad76849 | 23640 | derived:unar-nr:afe-epsf-translator.hqx |
| derived-Eagle.sit | 93437fa7539bd958f9bb3f79aba4ef86ccdcc559aee5e847e5c8625cfc53fe8d | 27933 | derived:unar-nr:eagle.sit |
| derived-EasyFind.dmg.sit | 99a499c0d2d23d3a5a999d74ededcf5b2d49b5c9fcdfa238aa6239a000e607db | 210029 | derived:unar-nr:easyfind-32.hqx |
| derived-Easy_Envelopes_Plus_1.5c.Sit | d803711e44f9965a18730c40134821137fd89ac9d891292db75535a772e5a3e0 | 64819 | derived:unar-nr:easy15c.sit |
| derived-Easy_Errors_1.11.sit | ff877dd5e3fda1d53240b424bee663cdaa58fa5833ce7427c6ed62ecadc40536 | 45954 | derived:unar-nr:easy-errors-111.hqx |
| derived-Education7.1.cpt | 2dc051415ab02da4a0075f749a78fa33ff8279295b3b872135c9935cbcde1ac2 | 85072 | derived:unar-nr:education71.cpt |
| derived-EmpireBuilderDemo.sit | 2683df40fc33603e60a0017eae5a1e981ec44db5d7c5970f335d2c9ed9add2f9 | 278294 | derived:unar-nr:empiredemo.sit |
| derived-Expand_Now_1.0.1.sea | 8e8993b925a9d3270cba7d58d769562fc85158a1db72cd9b1d8244905cbba8f9 | 61824 | derived:unar-nr:now-compress-expander-101.hqx |
| derived-Export.sit | 522af809d657160b4e190a17d1e47066004080e9bc6c8e3234e82ba82e55bd9d | 1615 | derived:unar-nr:export-hc.hqx |
| derived-Expr_-_MSWord.sit | b74e6086033e689b3bb19d0f5617e2191e9e7c549de333b58ca59ae88dd0e03a | 7218 | derived:unar-nr:exprmsword.sit |
| derived-ExtraDAs.sit | 30ba4977e435242d055cfc8469fcb29a0d81921942b760151d332bfd48e89825 | 5113 | derived:unar-nr:extradas.sit |
| derived-Extractor.sit | 8cef3e7ce79a43b67f547c3fc3514ac3f5ae6ca186d7e01a1f1d1dc5dce16c58 | 19223 | derived:unar-nr:extractor-121.hqx |
| derived-FCB_Inspector_1.1.sit | 464a4d04fed779e6200778c6348cbc7aa942e0bb0f25651cbd39d1771fae86be | 16599 | derived:unar-nr:fcb_inspector11.sit |
| derived-FI22.CPT | 95105dfa32dece351b2c4514a1871c0d72593e92d4ee65ffb011a6e679100daf | 48172 | derived:unar-nr:fi22.cpt |
| derived-FI22B1.cpt | b3a9495324e8f9e5249ad442d05f35dc0c42b1bcab8f4c06976dbe93b555b97f | 48928 | derived:unar-nr:flashit22b1.cpt |
| derived-FastEnvelope.sit | 40416c0ee97f8c6cc1576066f32db68e12c65dc35ff09fb0ff95287d67bf302c | 212997 | derived:unar-nr:fastenvelope.sit |
| derived-Finder_Sounds_1.3.sea | 6e95c66039a297994c32ced59fd94f74ba399a473051241d41264bbbe00a65ca | 134551 | derived:unar-nr:findersounds13.sea |
| derived-Firefly01_Folder.sit | 1c9345515e61bc6055812ad3f96e433e0396687ce0e3306ef0088ca1c40b85e9 | 55933 | derived:unar-nr:firefly.hqx |
| derived-FirstClass_Demo.cpt | d151afcfc580281fab9ec006438268ca9f5f36b4104f7b972b44b3e1c289cc6c | 248879 | derived:unar-nr:firstclassdemo.cpt |
| derived-FloatingNotes.sit | 2ee48248b5e16ee6706bb9847ab7c6ce23aca5160802ee868138304cbf122a1d | 205334 | derived:unar-nr:floating-notes-11.hqx |
| derived-FontInfo.sit | be38f05c784ebfdcfd98e8ba43e81290acb4b0a4f12d4e96e0f7934d610fc165 | 17763 | derived:unar-nr:fontinfo.sit |
| derived-Fractional_Widths.sit | b5acdf7aa03ffbb8ec52cc80ec8a07a0496bbfb1245a4d8a84356947a2214e2b | 1974 | derived:unar-nr:fractionalwidths.sit |
| derived-GNU_Chess_3.0.cpt | 12772045f44004b4293b9b67f5851639070f30ca1d997be8a70a261c066ed27a | 130880 | derived:unar-nr:gnuchess30.cpt |
| derived-GREPFileRename_1.01_.sit | 5e22dc9b1c1f307f4cefabe68a527bbadf331321c3c71cdbac0d09745c8785c1 | 22924 | derived:unar-nr:grepfile-rename-101.hqx |
| derived-Gantt_Chart.sit | 7d8de1ea93529f665f6b75cd79d08c00734a7958a6e6b486752de44587f6bf02 | 112862 | derived:unar-nr:gantt-chart-fmpro-20.hqx |
| derived-Greg_s_Buttons.cpt | 8aa463c887396a7997d8733b60604cc2fef6cebe8d027faaab03c3b71fb3854c | 9923 | derived:unar-nr:gregsbuttons.cpt |
| derived-Guy_s_Mac_Consultants.cpt | 54cb9f5735b3609d6f0f5da6eb8b0de2151031f7e24f48bb3a1e59f31ea94b85 | 94671 | derived:unar-nr:guysmacconsultants.sea |
| derived-HQXer_1.1.sit | d3dd99682721886f9e37ba18885a36d64ce1d35c5a414d46959f77365c32da6e | 36433 | derived:unar-nr:hqxer-11.hqx |
| derived-Helium_1.0.sit | 1c78a081482189ab50c25ba813ef552942e98fa2190ebe94fb0556e661351239 | 26951 | derived:unar-nr:helium10.sit |
| derived-INITLoader.sit | ef0888464861888ff4c25d6841d9952a17951bf01b621ac66375462383c3c8bd | 28680 | derived:unar-nr:initloader.sit |
| derived-INTRECHO.pak | ab32da9f42d88b4a8a3f52b0e158570acb1f093242f574374f4db118b32f6b41 | 413417 | derived:member:ie111sep.zip:INTRECHO.PAK |
| derived-IbacomSecurity1.0.sit | f34155277b93e822ed89821a5d01128aae7bca6c8753cbc7d44ab702accc81eb | 63426 | derived:unar-nr:ibacom-security-10.hqx |
| derived-Indexer_Script_1.0.sit | d17316906120658c91e512eaf0e823efd5e9fa9919d6d995db54b4f732c34a7d | 14204 | derived:unar-nr:indexer-script-10-as.hqx |
| derived-Infinity_Rasterizer_1.2__.sit | efde7c642d3ce82c41b4ff3cf7330975d986ee1b54cb400d7a8fa9c9f30fbfce | 31248 | derived:unar-nr:rasterizer-12.hqx |
| derived-InfoStack_folder.sit | 5f71a7a9b0db0faadf3d292e21e962b4b6edd1a1f024432c400902656e48af27 | 66513 | derived:unar-nr:graphic-arts-info-hc.hqx |
| derived-Init_Escape.cpt | 473c72c801f830c3125cda22afb0b781a3dc6f2714e8d43caf0c668178151bd3 | 13709 | derived:unar-nr:initescape.cpt |
| derived-Inside_Mac_DA_2.0_demo.sea | 81b610816967b7144b5be100a369f6ae29b2a11cfbb9b857b8427e9d832d17ea | 69156 | derived:unar-nr:insidemacda20demo.sea |
| derived-Jobs_Quote.sit | b46b662d25dcc139477b558e8ca05fe58043cc472abcc66b474e662c8e9cafd8 | 23896 | derived:unar-nr:jobs-quote.hqx |
| derived-Jump_Start_1.4.sit | 1a8154f8c77e011f574daa254c4a3011c66e37f0312994da0d2a83567babaaae | 33927 | derived:unar-nr:jumpstart14.sit |
| derived-Kermit_0.98_63_.cpt | 8b31986324ecf1a13a9d660edd4ab8c20005e04c9f7ff006272a56c326c702c0 | 145343 | derived:unar-nr:kermit09863.cpt |
| derived-KeyGraphics.sit | c19da9a16a6741d0fedf2ea666c949476c1acfe3a39ba6c67e7d82b8fbc444f5 | 4611 | derived:unar-nr:key-graphics.hqx |
| derived-Key_Values__.sit | d36ea155b050d712a4a4cd7782d5c6b4618a0f8006d747ebf39de175c486e7ef | 7585 | derived:unar-nr:key-values.hqx |
| derived-KySw-1.9.3.sit | 4cb8beb7b9b72c31a66cc88f8878d20f14eb4af5f6115c05b81982b8f4676b67 | 41284 | derived:unar-nr:keyboardswitcher193.sit |
| derived-LHA_Expander_1.0.3.sea | 474367151a5428a628f34c3a12c1094237e16b822a921ad1a0a1b9b0c3ad5516 | 79182 | derived:unar-nr:lha-expander-103.hqx |
| derived-LZWRes.sit | 770df3b9da24b51e0dbd5ccf58998cff170f5266fca9c95b2f6103aea526513c | 16427 | derived:unar-nr:lzwres.sit |
| derived-LaserChase_.sit | cea227e285989f86fc77027f21d7ad48355815c4073d71abc6e64022d4b1a21e | 25197 | derived:unar-nr:laserchase.sit |
| derived-LeeMail1.1.sea | 7d84a612b7835affdf5f82dca1db1ba17009c81a3220100825b5b9b202a0e47a | 69744 | derived:unar-nr:leemail11.sea |
| derived-LetterGothic-EGG-0_Rel_4.1c.sit | 8ca15c0847496ac0bb84fc294579f021bc0837b2e872d66d7e3274873e0640fb | 79662 | derived:unar-nr:letter-gothic-egg-0.hqx |
| derived-Library_ISBN_Barcoder.sit | 47f997a4015e4dd7e1ff4f5cf21fcfacb23c1f64fb55d95f296e368746c406b3 | 202454 | derived:unar-nr:library-isbn-barcoder-101.hqx |
| derived-Look_Mom__No_Hands__1.5.1.s.1 | 916e118cda3ec16a0eef3ffdc55ab6b92b7077c6dbd13f757395e6de32b99b26 | 66579 | derived:unar-nr:look-mom-no-hands-151.hqx |
| derived-MACUUCODE1.0.5_Folder.sit | 07d5cccf3a8839a43134470da8bb995f18e6f802f9ec7a7590d3b5c2f1d5e1a8 | 20533 | derived:unar-nr:mac-uucode-105.hqx |
| derived-MAZv143.sea | fd4d2b1035dd46b2a2001b07a2d51429c71c2bd42c6a1245b43ad98440cc4cf0 | 50277 | derived:unar-nr:maz143.sea |
| derived-MUSFMT10.ZIP | cac2ccf0d994b8d987dd2f020c6f06cda29810613a4bb32ceb60afdeac424352 | 171960 | derived:unar-nr:music-file-formats-10.hqx |
| derived-M_ire_3.22.cpt | 928767658fcd982daf2f765b90e352dee7560e95e115937d887d779917236e4b | 64007 | derived:unar-nr:moire322.cpt |
| derived-Mac-Error-Codes.sit | 2be098185334a02d7ffd4d63cc4c8b62bc664e50f4aeb775334d7e6cc1e909ab | 54727 | derived:unar-nr:mac-error-codes-de.hqx |
| derived-Mac2MB.cpt | 6a06491a23d99e914f59ec2059c6ad9db2c9465b2a7ef0a9eee72fb74fc1564e | 8714 | derived:unar-nr:afe-mac-to-macbinary.hqx |
| derived-MacAClock101.sit | 8f0327452e821601f4c19fc511427c01abe1b5f8d2b4720833dc16507929e1df | 22430 | derived:unar-nr:macaclock101.sit |
| derived-MacBinary.sit | 34b218fbb2c8ee79df87c6dea8a7888af4d6bf41acddb12e7ed3971a47e7bd7b | 18833 | derived:unar-nr:mac-binary-101.hqx |
| derived-MacBinary_II__1.0.1.sit | 960255fce6f59861a1d02909e143adfd4d386449c7476d07366c4aeac57c06d1 | 18041 | derived:unar-nr:mac-binary-ii-plus-101.hqx |
| derived-MacCPIO_v0.2.sit | d6c77680a0d0d2739e34cc69ab86d434b9069b155b968f423c31affeff3e552c | 17769 | derived:unar-nr:mac-cpio-02.hqx |
| derived-MacEncrypt.sit | 4eb00267b5a1b4f7741b9605278c61c0bc363a80f6ce48bcd0b62b167eb26db9 | 31359 | derived:unar-nr:mac-encrypt-20.hqx |
| derived-MacErrors2.0_folder.sit | e5f0e5822b9cca7b96a458546710ac37e5f5177e87b65f418598c1f9108249be | 44098 | derived:unar-nr:mac-errors-20.hqx |
| derived-MacGzip.sit | b8caca9f8c99bc7668750e2af096b54fdd91ecd3e73278e81ef2de2a2a699e37 | 4618 | derived:unar-nr:macgzip.hqx |
| derived-MacKermit_N2A.cmp | d01aeedc16fc2c52ed11a00f02459fcb48ac1de8bdf73430ac1667cddf25bfa0 | 219212 | derived:unar-nr:mackermitn2a.sea |
| derived-MacLHa_2.00.sit | 6e0fb2f2754b61138fc6c12f2d9e73c51df16a34f73bb017ccf73a61f955c942 | 51808 | derived:unar-nr:maclha200.sit |
| derived-MacLights_v1.0a1.cpt | f67a94d57537ec0a29f800a81908d4ecf8016dac99820ddfd7fddcb6f60a5a38 | 12725 | derived:unar-nr:maclights10a1.cpt |
| derived-MacMeter.sit | 3b4af6c47e7d206d8fcfca91159a6e345d0824d5c66ffb231b1348cb90764b9e | 49157 | derived:unar-nr:macmeter.sit |
| derived-MacOS_Permissions_Lister_1..sit | ca8bca5ea42d4c8f29013f9b3f77ef998715492fdb0fdc1455bdb1cd4300a723 | 8301 | derived:unar-nr:macos-perm-list-101.hqx |
| derived-MacPass390.sea | d1a2b1d13ba72ba9fbc4b01b06c743cb8df94bda2b810b453678c52fed317bab | 155792 | derived:unar-nr:macpass390.sea |
| derived-MacPost-Client-SW-1.0b6.cpt | f3bc7a1a2e9a269b695d126e57ab6dd7adfda2c81918d805063b746ba24727e9 | 150033 | derived:unar-nr:macpostclient10b6sw.cpt |
| derived-MacPost-Client-US-1.0b6.cpt | 27fd94e030b3dde1cf49da489ad8abd133dad2fc9996025acff109fafb8c390c | 171258 | derived:unar-nr:macpostclient10b6us.cpt |
| derived-MacPost-Server-10b6.cpt | 92381875b6bc6df2f4295698892bdf83793b5b8264f63eb4466713602af72c23 | 216104 | derived:unar-nr:macpostserver10b6.cpt |
| derived-MacROT13.cpt | 3fcfbdcafa0f5179b6f894953e25e68159175f8ebb3f76a799f7c6ad7b457166 | 3309 | derived:unar-nr:mac-rot13.hqx |
| derived-MacUnRAR11.sit | 67ee6d7b86933295162106cd76785b2df76537f2b0042875df31da6551e467fe | 79374 | derived:unar-nr:mac-unrar-11.hqx |
| derived-MacWEEK_Online__93_Index.sit | 4adc87a7d79ade25070ac1e3f75994ab6cfbe7f0c0aeb2107dc44f054340f169 | 77370 | derived:unar-nr:macweek-index-93.hqx |
| derived-MacWeek_Index.txt.sit | b2290cfd24ea13ae9159b36b0669a1629c4d2854da6ad87339ee7f6672f10dae | 5967 | derived:unar-nr:macweek-reviews-93.hqx |
| derived-MacWoof_1.2.cpt | 01b599898314fea963f1e80d96790fe7617786779c9669788b3522d9c7521ec5 | 175029 | derived:unar-nr:macwoof12.cpt |
| derived-MacZOO2.1.cpt | 58856060a09124189900076f56978544504569001e60a69fbf1834847a4db7e9 | 61641 | derived:unar-nr:maczoo-21.hqx |
| derived-Mac_ASCII.sit | 7205d9ef742a800830d103faf6e667ff54295e3b316e5246587a4763a78236bf | 35031 | derived:unar-nr:macascii.sit |
| derived-Mac_Easter_Eggs_1.2.sit | b747bdb7354cba1b41b2b523ca5158b2ac1ff001b4a4f1441ccfeb2f7a8c1fac | 113215 | derived:unar-nr:mac-easter-eggs-12.hqx |
| derived-Mac_Storage_FAQ.sit | 42fee72fe50e6b7aa00807ff86a3fce15f3268adca01c2ed5d93ec1c29c32be0 | 43563 | derived:unar-nr:mac-storage-faq.hqx |
| derived-Mac_to_VGA_Adapters_1.0.sit | d7a7c85c55d604d860501bc0acd3953a5706d34ab9982d354046f8565ab988ed | 5259 | derived:unar-nr:mac-to-vga-adapters-10.hqx |
| derived-MacburgerHelper.sit | 35241a56996b01dc4a052356dab4837141ecb15764fa6625cd29a20934c445dc | 259379 | derived:unar-nr:macburger-helper.hqx |
| derived-Manager10b1.sit | 48ec38accef3973f7818dd008b3c3f0e546836a120d32093c4bada744e24c780 | 71269 | derived:unar-nr:macpostmanager10b1.sit |
| derived-Mankato_Halfwit.sit | 6d4f40a05a09a96669a5c80757520c7717e1c36d0e0633d54a12112b4046079e | 76402 | derived:unar-nr:mankato-halfwit.hqx |
| derived-McSink70_da.sit | 933d02d3db53333324fbcd535bc6a9c53ae2170ad305f20eb94ceb9867c05a93 | 73747 | derived:unar-nr:mcsink70da.sit |
| derived-McSink_files70.sit | 5a71e67a52ff16ef4ea6939a30532a2e6f9d00746646fe4449bc613281105327 | 44817 | derived:unar-nr:mcsink70files.sit |
| derived-MemoirDA1.1.sit | 88c31fc8d7dfa16c62976eb2c1fa9ea745ae470496badada7bfd11fe8e628c6e | 5676 | derived:unar-nr:memoirda11.sit |
| derived-Memory_Manager_INIT.cpt | a5bc08e8f01a295e2235e796a943cfa61acae321e2bbfcf75823a56d045047d6 | 14013 | derived:unar-nr:memorymanager.cpt |
| derived-Mews_1.4.1.sit | 3b134349f68755f76922eef521b09c1b3da4719bf99c9008945c6c1c2b88411f | 270231 | derived:unar-nr:mews141.sit |
| derived-MiniScreen_INIT_1.2.SIT | 3abaa1ad0b82132e521c08cc8e275febdcda1dd60ffed5841af1851db028cab1 | 5140 | derived:unar-nr:miniscreen12.sit |
| derived-Mombasa.sit | f2b46c42588a4d76034f745d49deb2dc72d2f8ed5e670b52d41398c887967212 | 93966 | derived:unar-nr:mombasa.sit |
| derived-MooMooEncode_1.7_Folder.sit | 3a92d4019eba411b871a26174b6f33ecff893422a0224c48692f4dbc4c182279 | 93806 | derived:unar-nr:moo-moo-encode-17.hqx |
| derived-MountImage_1.2b2.cpt | 4a21e85e17770adc0800e598bf69ddb532e8aaf591220d024a69874781934bc6 | 6700 | derived:unar-nr:mountimage12b2.cpt |
| derived-Multi-station-320.sit | 36aca58d8aa38586c451a329f1a644cb36402061bc53c0c9a2d5915fb12792da | 100771 | derived:unar-nr:multistation320.sit |
| derived-Mystic_8-Ball.sit | e8e80cb6fd3a491072028c5af9d8021590d9d9be6b9cd6b9b05b8df4f190c130 | 219363 | derived:unar-nr:mystic_8-ball.sit.bin |
| derived-Network_Time_1.0.1.sit | 8b47010cbcb677eeec983d2a66efb0826d9b3bbf1e4ba26d839ab0199025600c | 88126 | derived:unar-nr:networktime101.sit |
| derived-New_Python.sit | b0963fd9f03d03176deb0d42f63bff7e47b648506d161d9c7853cb375002e4f3 | 80071 | derived:unar-nr:newpython.sit |
| derived-Newer1.1.1.cpt | 31841008cfed967ddf929422a2b67fccb814b6798bacbf5d84db44820eedd479 | 69414 | derived:unar-nr:newer111.cpt |
| derived-NiftyDrag1.4e.sit | 3a5c4fa0776ca2d90c07a347420738d961e94a9723a799c3941e7be8348f0d46 | 63585 | derived:unar-nr:nifty-drag-14.hqx |
| derived-NumberCrunch.sit | 6ff63c324909bda777ad0b6c5dffed149d4aed312fe79069430a0bc33e3fc934 | 65787 | derived:unar-nr:numbercrunch.sit |
| derived-Nuntius1.1a2.sea | a34b83a3db3c6e4a3d80755e17f9339b5a84e22ff52ee761e5ee136066ef93b9 | 257205 | derived:unar-nr:nuntius11a2.sea |
| derived-Nuntius1.1a2.src.sea | 85ddeff5bf66f3e25344c073f62385efcdd8288a5d3f30677d7296abc448b010 | 254268 | derived:unar-nr:nuntius11a2src.sea |
| derived-OTCFM68KGlue.sit | 1edf18fc538aa359a256c9b310db21392fdaddf566aea02f6b9f7605ca3d36c0 | 211763 | derived:unar-nr:otc-fm-68k-glue.hqx |
| derived-Orbit3d_1.0..sit | 48f0baad32d3dc6eb3578353b8a2f4d6a05be6f8ea0a3aff9fb064240b6cdebc | 177396 | derived:unar-nr:orbit-3d-10.hqx |
| derived-PCCTS.tar | d1457236fa0361b88edeec1be61e598b0144a6db9053f7166efce29df19ae075 | 286720 | derived:unar-nr:PCCTS.tar.gz |
| derived-PC_Errors___Help_1.1.sit | e8f31efc779214740622d0dafbd349ebdd0440748f6f752a88cd724349db2eb7 | 60440 | derived:unar-nr:pc-errors-and-help-11-hc.hqx |
| derived-PFPv1.5.sea | 6eb8ab2ff4a9e432210ad2b329faf759e51b0c39dab32d0e0676a32c7e7ea1f8 | 49495 | derived:unar-nr:privacy-for-pals-15.hqx |
| derived-PICMeUp.sit | 130c4c624e4ef940a3f25ba2b57897b6e830fc443c64aee3003d456f93acb761 | 44571 | derived:unar-nr:picmeup.sit |
| derived-PKG_Translator.sit | 56c5e58f0471fee6da7901323d50cdce3ac871dcc5cb394f33d6045926a1727b | 39820 | derived:unar-nr:pkgtranslator.sit |
| derived-PUP__Decryptor_v2.0.sit | bb8b5992c2d68f7e456acc3b80a63a528e6ec9c99b7de5cb62ff694436f48e09 | 11475 | derived:unar-nr:pup-decryptor-20.hqx |
| derived-PackIt.pit | fe0b4cc3785cd5fb23172d4c8a221cbf88278dc4e1cfd1de954b1a0d5e4958ac | 61843 | derived:unar-nr:packit.pit_.bin |
| derived-Password.sit | 19cd7db52e232efb799a091a9dcbeab7884d94b650072cba1406b7e9dd7fade6 | 7504 | derived:unar-nr:password.sit |
| derived-Pcal2.96.cpt | 20e08ee085f778607c689dd78a72e0769361cf7b3362baffa0f6148a1d615d0d | 29506 | derived:unar-nr:pcal296.cpt |
| derived-People_Lister_1.1-Sv.sit | 04c03d4ae92cab7f2a5d379f530ed049f35d176ee4dc5dc8794b2e9bf52933ec | 162393 | derived:unar-nr:people-lister-11-sv.hqx |
| derived-Phonebook_Plus.sit | 3a55671833005c9a75443d9305631d2a0c5d9e96458717c79207422b2660509f | 220907 | derived:unar-nr:phonebook-plus-373.hqx |
| derived-Pict2Pict_0.6.3.cpt | 142a82704106fc63be15b9a4271543daefabc0c4a2149483226582f33be0a2ff | 7188 | derived:unar-nr:pict-to-pict.hqx |
| derived-Player-Pro410.sit | 997916ccd32aa43ffb04f61354651f20f4b7cfa75c1476db63171c497f8bfd75 | 196401 | derived:unar-nr:Player-Pro410.sit.bin |
| derived-Poly2.sit | 784f28bf62c229a2681c1722a4b32ee46395257d9b25956fc3bfcd39cbbef224 | 143253 | derived:unar-nr:poly2.sit |
| derived-Polyglot.dmg.sit | 9ef80d0f5e21287a6c07d13b9229c12025a81e86b697356144c0512aa52bc3c6 | 80382 | derived:unar-nr:polyglot.hqx |
| derived-PopChar.cpt | 8e3fa975f7012274c4f00d9b50a0976cb0a7e96dc8f15cf14b786dfcf302f942 | 26699 | derived:unar-nr:popchar110.cpt |
| derived-PowerPC_Mac_Prices.sit | bd3f511032cada7e24fc8fcf540daa1a1f703aa46a7703370f816a1c41e47eda | 4669 | derived:unar-nr:ppc-mac-prices.hqx |
| derived-Power_Macintosh_PRs.sit | 621749aae60b2865b5323b0df70a238d6de190f7c303d44ff302bc0134e0afc7 | 15787 | derived:unar-nr:ppc-press-releases-94-03-14.hqx |
| derived-Privacy___Encryption.sit | c85238508568d778e3d438c5ea29d83422cd2bbfed9398a57741ec105d4a3299 | 47624 | derived:unar-nr:privacy-encryption.hqx |
| derived-PuzzleGetter_0.8.sit | 2d39e630fed1bc3152c47f92a334025db20aa2c2dea226d8c16848e3adb9bca1 | 92510 | derived:unar-nr:puzzle-getter-08.hqx |
| derived-QK_2.1_icon_family.sit | 290667e0c585da9ed4cc33ff8854a7f8d1b35ff90d7b2cf419782063fd64b1df | 6798 | derived:unar-nr:sitopt-wild-QK21icons.sea.bin |
| derived-QuickConverter.sit | 18b89e64e3699a2aa7d6ecbba72da73d82fc4556703bad1cfcd397ccc091ad98 | 32745 | derived:unar-nr:quick-converter-15.hqx |
| derived-QuickView.sit | f34a9fc4a718d479f7d98d6bbabbe13d936be0463b7b8731e0e07cb9b33fa5e2 | 13235 | derived:unar-nr:quickview.sit |
| derived-Quill1.20.sit | a06a91129e0043c4e69e68b395d058d4eb7df97272d912c46b4a22ef18ff5300 | 16207 | derived:unar-nr:quill120.sit |
| derived-QuoEdit_mini_1.1.sit | 4b9cdd81c88b5361f473a31b23a86063da29faaeb98f93f3bd34cbcded9e1b33 | 40558 | derived:unar-nr:quo-edit-mini-11.hqx |
| derived-QuoVadis.cpt | 88f4aac25950698eae3fab8f9eb9ac79f6b930473f2f93ea76aeacf6b15a7b55 | 56487 | derived:unar-nr:quovadis.cpt |
| derived-R.P.Converter_v.1.1__.sit | 48ac06cb11145f1d612b5422d500cad8d664a56c83431195c2afa88459b94823 | 7890 | derived:unar-nr:rp-converter-11-hc.hqx |
| derived-RECIPE10.CPT | 4190bae2df03e3cf59542be8dace95d5a81091ba53c9b1fd03a08db1481a7535 | 104643 | derived:unar-nr:recipe10.cpt |
| derived-RIPEM_Mac_0.8b2_folder.sit | 71b0254320dcf6d7674d459a2e1a81fcdaac1a9f03308753ef8a20922dbb8c65 | 136377 | derived:unar-nr:ripem-mac-08b2.hqx |
| derived-RTF-_TeX.sit | 7b071cb4f9a32ada5204862511976c7788affccdb4df1bb8709d2b6c4cbbf5f6 | 99217 | derived:unar-nr:rtf-to-tex-101.hqx |
| derived-RWAsm_Folder.sit | c16ddfc403361bbb27d9aa0281f4d328bfdcd0a88b878e54ab9e2a424352923d | 66069 | derived:unar-nr:rwasm-202.hqx |
| derived-Remember__V2.1.2.SEA | 19d5181959a206c41f94f210af895fd3dc8d6c7bcbcb8ecb5bd741178ba26fcf | 151405 | derived:unar-nr:remember212.sea |
| derived-ResHandler2.1.sit | a7baef01895430b28498b5da61ecac6bdc938f9c96ccec05690eddc4e8b44ec2 | 7739 | derived:unar-nr:reshandler21.sit |
| derived-ResMasterDA.sit | ce47fb589b7076a0794b3ead24a14673db1d71ae5d3fe2c69b6ba7e1a1bd2a92 | 24020 | derived:unar-nr:resmaster.sit |
| derived-Retrospect2iPatch.sit | 6a7925fc96289e1561c233c70849e6cab32de419e2cda70951590f0666d3aa89 | 28161 | derived:unar-nr:retrospect-2i-patch.hqx |
| derived-Robert_s_Text_Cleanup.sit | 4df95148cda6aa7b1ffcef7b4a4c5ccb0553be60a25a41397bbe40a45650db90 | 55457 | derived:unar-nr:robert_s-text-cleanup-10.hqx |
| derived-SCSIOdometer_v1.2.cpt | beb97bfef28c0bb9dc6863e98d48aa2528360e0b4951cd93f21de283259df4be | 10263 | derived:unar-nr:scsiodometer12.cpt |
| derived-SD__Utilities.x | d8a2b9033f2be1d11dce6a51cf6d8d3a0e7f838ef6f8ec486668cea3ccfacedd | 14078 | derived:member:super-disk-utility.hqx:SD! Utilities.x |
| derived-SITdoc.sit | 3e797f5f6f04f1b951d29cfb0bc77a96d81516aa2448859a04bce293caefd504 | 33612 | derived:unar-nr:sitdoc.sit |
| derived-SNDPatchV2.sit | 1102b6b5a6c158ef123e40758d8b5929691512de3c408642e65e279f00764317 | 64383 | derived:unar-nr:sndpatch2.sit |
| derived-Sabine_Doscbthm.sit | 744aceae203bcf195d88d73d3774e44d5113bc96abf6b8c354f8c59bc8aec68f | 14571 | derived:unar-nr:sabine-doscbthm.hqx |
| derived-Scope.sit | f34c6c7fd23945a35824fd67ce742ab5c649d548c0fee1cd367e24cbdf7f546b | 22907 | derived:unar-nr:scope.sit |
| derived-Script_Palette.sit.1 | a6bdf42307fc398bb54f6de8b7aef0704988ab04f6e9f67a875824d05f93d158 | 67928 | derived:unar-nr:script-palette.hqx |
| derived-ScrollbarPattern.sit | a0596913f7a8f52983248c8417248314776f0c0a86bba219f235dc69bda39221 | 3701 | derived:unar-nr:scrollbarpattern.sit |
| derived-Set_Volume.sit | d0a38859be3c83fa9b58ead9947b2b6ff1ead0f701b9eee6ecc6fac4ec554663 | 3541 | derived:unar-nr:setvolume.sit |
| derived-Sierpinski-Triangeln_1-swe.sit | 38b4cee885741059f6c887184403d188247262720800a55449df0da4d5aa6c6e | 6505 | derived:unar-nr:sierpinski-triangeln-1-swe.hqx |
| derived-SigmaEdit.sit | 5671df6f7bcb47c522678811bf2e0ff5f4b842ce5290b3e4aa549be68c67f709 | 50187 | derived:unar-nr:sigmaedit.sit |
| derived-SignalEditor_V1.21.sit | 8bfeb8a611f6e1327228bdcf14500819bf2cd542983688e0c316d1b527b3d5f9 | 113524 | derived:unar-nr:signaleditor121.sit |
| derived-Simsonite_v1.1.cpt | 4e217850c3ced18e07bd34f11326799fc51a92cc469a2326129f326e7227f5b8 | 4414 | derived:unar-nr:simsonite11.cpt |
| derived-SitExpand_1.01.sea | ae883b5d4cabd1d414d656d49f7ec7b37fe6df52671d467e8a7b1fc7d88604d7 | 9891 | derived:unar-nr:sit-expand-101.hqx |
| derived-SitRep2.sit | 0269f36ec028e622927599c43a2f2a99e7de38bea540fb4dc5c9b065e0df87c4 | 48069 | derived:unar-nr:sitrep2.sit |
| derived-SitToCpt_v1.10.cpt | 92ad62f40ce899362037fe2c5324ea42c0d720d58d3fb735d7d4971547f884a9 | 18386 | derived:unar-nr:sit-cpt-110.hqx |
| derived-SmartKeys_2.sea | 3bb38233b4395f6b5a1443f7846976c728d7887936cbce86a90ecfa487d8e2fe | 26658 | derived:unar-nr:smartkeys2.sea |
| derived-SmartSaver.sit | 66d8aec00e94922aa3ffeb956a9c4eea2fee38d88d0f96d1484ab30cc932458c | 102438 | derived:unar-nr:smart-saver-34.hqx |
| derived-Sniffles_2.0.sit.1 | c79aa78ce2540e97f36aa77b10bbfc428d468ad632b2402026b021fa9a46a463 | 84049 | derived:unar-nr:sniffles-20.hqx |
| derived-Snow.sit | 90d1b6a5a27144a3f0271c5ae8f1d6444392193b70d3272a6fd30a7d9a765a90 | 7087 | derived:unar-nr:snow.sit |
| derived-SocStylev1.fp3.sit | 9414558705877ed0f145dc27f74386331e82d88b019a42b71061efbf5d941388 | 78792 | derived:unar-nr:social-styles-assessment.hqx |
| derived-SoundEdit_icon_family.sit | a679294d93c20e86b808fd7d887399417b02922353cfe0f6d630aa0551cd8e13 | 4469 | derived:unar-nr:sitopt-wild-SoundEditicons.sea.bin |
| derived-SoundExtractor.cpt | a0fc88e78f091cea6f5b0c5623e6b27efdedc7ee18d1c98878c0785166f0ebd8 | 13799 | derived:unar-nr:soundextractor10.cpt |
| derived-SoundTracker.cpt | ca6294096bfadf23031e0714f1e6636c83cc58d1455278cc6c69a0d2e56aefb1 | 97171 | derived:unar-nr:macsoundtracker.cpt |
| derived-Sound_Scrap_DA.sea | d9f8adb71b2243f1ace698bbfffb00811780a034d9fda086dd1fa5b886e05e6f | 15198 | derived:unar-nr:soundscrapda.sea |
| derived-SpaceSaver_5.0.1_Updater.sit | c945c7c25c81f35e8b7b2d6ab9fa8b64772337bf9bc878d0d73ea16d93092d67 | 135412 | derived:unar-nr:space-saver-update-501.hqx |
| derived-SpectreGCR3.0keymap.cpt | 70d0046f02751d6a8dec7acf7394e8c8181a5620fe9d1e5c2096fc1167a9da7d | 6158 | derived:unar-nr:spectregcr30keymap.cpt |
| derived-Speed_Beep.sea | d77fe4af2947c7cbf8ae60b09de9018749658ac0359b9927b21271b2d47cb4c0 | 39129 | derived:unar-nr:speedbeep.sea |
| derived-SplitsVille_1.0.1__.sit | 4ad27fccf5aaf9ea45da009f415c691f6576715b5b6f2acb71e5e738072466e4 | 163672 | derived:unar-nr:splits-ville-101.hqx |
| derived-Spoydworks_Solitaire_1.2.1.cpt | 982776f0b8b7981e5695526517d4d5a3903bb4111067f2323af6c819eb334c07 | 56194 | derived:unar-nr:spoydworks121.cpt |
| derived-Star_Gate_Installer.sit | 3a66f8b7b19e6e22ba562995aec8ef1f0375b41216da5020aa34de4652a069a9 | 179696 | derived:unar-nr:star-gate-132.hqx |
| derived-Stego1a2.sit | dff7cbfd033fa19e38a65ef688d1c430c28bdd4d328114e216f519c118bf2a7c | 195759 | derived:unar-nr:stego-10a2.hqx |
| derived-StopWatch11.cpt | 38c23a36792f2b69354895880617ef5fcbef72fad83db13fdf93598ed30ec824 | 12239 | derived:unar-nr:stopwatch11.cpt |
| derived-StuffIt_AppleScripts.sit | 865d574e7b1ff723f47daa8ea96dfb2ee236767612436443db22e969a335f354 | 20075 | derived:unar-nr:stuffit-lite-scripts-as.hqx |
| derived-StuffIt_Commands_5.5.sit | 889be4400dfeee2174cedcb3886ed071c142d83510590c15e78e3643c00b93ae | 67008 | derived:unar-nr:stuffIt-commands-osax-55.hqx |
| derived-Stuff_Stuff__.sit | 7e12a905a17c127299a936d51dabe4aa1359e9dd8496d50619627a4f0b8d46c7 | 35272 | derived:unar-nr:stuff-stuff.hqx |
| derived-Stuff_and_Hex.sit | b5d0e14bb5cabdc36397591fc51de4bf0eb4183ecaba947364a24e7965535227 | 16070 | derived:unar-nr:stuff-and-hex-10.hqx |
| derived-Suitcase_2.1.4_Updater.sit | 55264b52590b0e06091af5b65229451446994c697ea6afa154eff9b30ada2103 | 49740 | derived:unar-nr:suitcase-214-update.bin |
| derived-Suitcase_II_Updater_1.2.10.cpt | c2f105d8cb5b8fe712f04db8bdc96d1584699949c1b6f4c39d180613a0c3db64 | 33583 | derived:unar-nr:suitcase1210upd.cpt |
| derived-Super_Boomerang_Fixer.cpt | 18e3574e86236d3896caa120b6ca32593915bc0dfe011617856c43dea2308a28 | 5082 | derived:unar-nr:superboomerangfixer.cpt |
| derived-SyntheticReferences2.0.sea | 0d9b85b861f1557b772165b4203990165fae7bbe7e0bec3dfd2936bcd5fd67de | 2932448 | derived:unar-nr:SyntheticReferences2.0.sea.bin |
| derived-SysErrTableDA.sit | ec3dbf0ccfbd6564eb3ede04e71194b51dab9852f28d7a1c9585031b0242ba6c | 24368 | derived:unar-nr:syserrtable30.sit |
| derived-SystemIdle.Sit | 8fd96d72fad3f599710b187834dd57fcd24fcc103491a47119d07556198603f2 | 18509 | derived:unar-nr:systemidle.sit |
| derived-TAXES99_Folder.sit | d30750c6e10ff94975521c548d886c783b957fefeb562965119867d1f03414a7 | 31450 | derived:unar-nr:taxes-99.hqx |
| derived-TIFF_AFE.sit | 158bc5660b090129698dc29e61d2be33fcc90f2b3007bcd1075f0676fd37b687 | 23628 | derived:unar-nr:afe-tiff-translator.hqx |
| derived-TPattDemo.sea | a7e7c7febe35c2214849ed21cd9aa2f510f6dea77dceb85943199875de6df2b9 | 196157 | derived:unar-nr:tpattdemo.sea |
| derived-TaxTemplates1990.sit | 938badfcf34ae99021babe0efc7b1d79ef808922f3896b2d50fb049e70c29bbd | 30312 | derived:unar-nr:taxtemplates1990.sit |
| derived-Teac_Utility_1.1_.sit | e95259a40fc0f9a008485be8aa7a1a62cbc56c023eb90a63b23c171862637bce | 12633 | derived:unar-nr:teacutil11.sit |
| derived-Telnet2.4tcp.sit | 6a8163f96b70bea7ab2264fcd293219f1aa91ff05482f2dacca8573ed379b02e | 172616 | derived:unar-nr:telnet24tcp.sit |
| derived-Termulator_2.03.sea | cb7efd116045d65a510691abb784760e8b133c097f394b58d5e97c5a9e9aaa8a | 72253 | derived:unar-nr:termulator203.sea |
| derived-Terrainman_2.0__.sea | 1a9b2d376f3f145e35169d0375620dffe3f7c83d0f32990c351a87309fa71408 | 167771 | derived:unar-nr:terrain-man-20.hqx |
| derived-TextConverter_1.0.1.sit | 6995841ec93105d8cd171122c0172849f4083ed92b277a713f268905918fd7c4 | 121602 | derived:unar-nr:text-converter-101.hqx |
| derived-ThePerfectWord.cpt.sea | 63cfc9bc31f9cc46d4d718f1d1c9f393910fe34ee7b429bca8c117426b4523e1 | 4293 | derived:unar-nr:the-perfect-word-as.hqx |
| derived-The_25th_Square102.cpt | d856b056040310f1a88527aec2b99ca3af747adeca13b42d48df9430a4e0746f | 79040 | derived:unar-nr:25thSquare102.cpt |
| derived-The_Journal_0.9.1.sit | 13ac9ece7ed0e65447bed9f320f3d799bf63844e811d676e8598a0550c51e224 | 82408 | derived:unar-nr:thejournal091.sit |
| derived-The_Lingo_Library_1.5_Mac.sit | 7e3f04e8fcf9fff4c0353ef69167b77894e30449d69a4e21b7401a211d85c58e | 152120 | derived:unar-nr:lingo-library-15.hqx |
| derived-TimbuktuIADActions1.0b1.sit | 16095e53c45a2a1315b700b26750050cdc4d45c788cb618e5e729e0b36dd5851 | 74189 | derived:unar-nr:timbuktu-iad-actions-10b1.hqx |
| derived-TogSndVol.sit | f83e9a3a41e41239e5b6a88b595c5c90ddf5178ea4d59c57695a6a1ea844a8f3 | 31362 | derived:unar-nr:togsndvol.sit |
| derived-TouchBASE.cpt | 3ffd453b3a8c37c6ff7b3ccc8196a01d9003634081233260afeb014e82e7401a | 101255 | derived:unar-nr:touchbase.cpt |
| derived-TransData.sit | cb71017c794a30cd089d13e0029c579ee9b1e7ad4dd7d5e097df3fa9b8ba3ed4 | 105791 | derived:unar-nr:trans-data.hqx |
| derived-TransLine.cpt | db7b2fd7689f0b8ec8a7c5aff962f7c4de16f72afc1c0af6b4d011a786ee9d35 | 29820 | derived:unar-nr:transline.cpt |
| derived-TranslatorPackage_v1.52.doc.sit | 844593e3803297d7b8c96038b9fc804623b230e37f3122ae4f8ddec0cddb68bc | 69635 | derived:unar-nr:translator-package-152-docs.hqx |
| derived-Troi-ClipSave-Plug-in1.1.sit | 0e5568730e7136996d5bf77acbe5f3247db00ad53d294a5c3bc342173a6df138 | 221991 | derived:unar-nr:troi-clipsave-plug-in-11.hqx |
| derived-Tron2.1.cpt | 90e72e8d90650d8339f05299781f155bbc66293a9ae1fe76f42633f34d59ce31 | 100349 | derived:unar-nr:nettron21.cpt |
| derived-TypoTapps_PlusTapps_2.0.sit | 88c393afc5c54fe3a93d76ffee1982cbe63ad40162a5b51b89534766847c4dcf | 208872 | derived:unar-nr:typotapps-plustapps-20.hqx |
| derived-UUCat1.1.cpt | f6e19336d00cae6abd239cdef9693c9285dc2ac8bfffd3717ebdfc5ee2a2a51f | 33703 | derived:unar-nr:uu-cat-10.hqx |
| derived-UUParser1.72.sea | 486c22b090e5029f5cd66133375168b35dd8c8ff174d4c73f598a5ab6a603e11 | 66272 | derived:unar-nr:uu-parser-172.hqx |
| derived-UUTool-FAT.sit | e41e1f5e0d2703f14676daa6fdd9f6a0da01cc600df4855599738836fa7aae10 | 64480 | derived:unar-nr:uu-tool-24.hqx |
| derived-Ultimate_Copland_1.1.sit.1 | d68f7bc1d369fff7d1361b9e50c54347fb51188b02ea5fced5ad3c7e52a55d6e | 154432 | derived:unar-nr:Ultimate_Copland_1.1.sit.bin |
| derived-UnStuffIt_.sea | 64f7b874bc3b3d280b95380d0f97b4efa5f7e4d21a654a36b19c3e2a03fcafcc | 70223 | derived:unar-nr:unstuffit-307.hqx |
| derived-UnStuff_PC__Install | 44ee43f380dd62f27499aa728de41094bae0112d7a83ce353c4f73ef4290c8a3 | 80789 | derived:unar-nr:unstuff-msdos.hqx |
| derived-UnUU_2.1US.sit | 782c1c4b3b5163cbc50f5485b5bf94bd326d696ead455d43b4e017b43e19faaf | 30648 | derived:unar-nr:un-uu-21.hqx |
| derived-Unix2Mac__.sit | a588e1190a90558297376b6adca1f8d7d7581302428aefcd154a4ffb9e5a2718 | 51720 | derived:unar-nr:unix-to-mac.hqx |
| derived-Unzip101.sit | b6c169b039b875459864c3490ca9fa188808a0e27b8bfffb01f4163ac23e00d5 | 72818 | derived:unar-nr:unzip101.sit |
| derived-Weather_2.2.sit | 94b3b797f33e48cb17c72ae422030ec3173bdcc540a93ea52e53e0c38338b99d | 175817 | derived:unar-nr:weather-22.hqx |
| derived-WhereSIT_1.4 | 8fecd9de0bdb7b729d4c7757f998724107c8e617538b1036c5864d5b0b503be5 | 66779 | derived:unar-nr:wheresit14.sit |
| derived-WindChooser.sit | 0c91dde254f196caf4cc5c7f0741cc9afa84c947c91c646bd2eec42f3611e8d6 | 23641 | derived:unar-nr:windchooser.sit |
| derived-Works_2.00e_Patch.sit | 2e8c7292c1272592ec60f637c415fd41ce990a0ae48d66682250be3a4717cfe0 | 7713 | derived:unar-nr:works200epatch.sit |
| derived-WorkstoWorks.cpt | 73426899a46190921b6c72d8dd64fecd5d2a8679554cbaa0002486b3b582d3ed | 7512 | derived:unar-nr:afe-appleworks-msworks.hqx |
| derived-XBitmap.sit | b440139b502e9156b25cb8cfb6bd8b93787cb0f6c5bc41a533d39d02a26c8e5e | 11410 | derived:unar-nr:x-bitmap.hqx |
| derived-XMenu.dmg.sit | a6b0f57d15c449044254bb40067227fb8caa4a623c767fa9c42e4f1a175d77f3 | 110807 | derived:unar-nr:x-menu-15.hqx |
| derived-XShelf_1.0.dmg.sit | 4b2009f57721007c3504f61edb0e076136fe8b812fbb1f856120c628d0293e34 | 94401 | derived:unar-nr:x-shelf-10.hqx |
| derived-XferIt_1.5b4.sea | f568dd1fb26a604c7ef4a46c9529ddaf906aab9b42985a3a30b5f2dc916a7e5a | 285495 | derived:unar-nr:xferit15b4.sea |
| derived-YP_Circuits_CC__.sit | 91d5f35cbecb15b62f90a07239b256480b10e3b38140b950bc83af654d638f47 | 203171 | derived:unar-nr:yp-circuits-cc-20.hqx |
| derived-YP_Magnetic_Force_1.0__.sit | c5b87e06f92bf14dab271fbed179c7adebc2d4a28d01146b3d1dec531337bca4 | 190283 | derived:unar-nr:yp-magnetic-force-10.hqx |
| derived-ZTerm9.cpt | c89fe2def2cbd68e85915ff3d09f74d64b082105625a58016b4afe63d3fbed57 | 189596 | derived:unar-nr:zterm09.cpt |
| derived-ZkandiSys_7.0.sea | 958c906c49effe44ed1f2a439356795704c9199aac1b3e867e495931f1301b7b | 7719 | derived:unar-nr:zkandisys70.sea |
| derived-_Draw_5.1.cpt | b593cc349f0bb4094369c577da2bf6f174e7ea6bdcfb45bed9be945737d99968 | 78123 | derived:unar-nr:appledraw51.cpt |
| derived-_bot_1.0.cpt | ade505dd91daf464cb7a79ec20aef7516c6cc87bb1beaf2c537bf614d3069ece | 241494 | derived:unar-nr:bot10.cpt |
| derived-_bot_docs.MacWrite.cpt | 44387619a865b638f59ad86b118443db22a0587229125d184dbb6c87ddd3637d | 99385 | derived:unar-nr:botdocs.cpt |
| derived-a2basic.dmg.sit | 40c2812b8e73d7af2f83633eee725bdee7188101944809a889c0a8fe7b191855 | 152942 | derived:unar-nr:a2basic-09.hqx |
| derived-alpha4.01.cpt | dfcc1d76e69ef118a7cb4339602b60c46f9d8eea347a3ab89501d4396b4531ec | 198749 | derived:unar-nr:alpha401.cpt |
| derived-apple.art.sit | e8af509a77c3256d986c3a46bf44e83c3ebd75d0b59d8a45a6609268e7861188 | 145596 | derived:unar-nr:apple-art.hqx |
| derived-back-slide-12.sit | 25ea952d09dbe1642c9077deb93b76aa9b55a800d9c9b5ebd6e8f9df5c7e51ae | 87064 | derived:unar-nr:back-slide-12-jv.hqx |
| derived-beaver-0.85.sit | aae8499109aae8d23b99c4bd0e256310a5dc46e121cca46596a857fbadb5ff71 | 186530 | derived:unar-nr:beaver085.sit |
| derived-boogers152.sit | fafe54ae39d9c83a73055d711dffb8589b27577a840dbf806a2ca99a22427180 | 141169 | derived:unar-nr:boogers-152.hqx |
| derived-boomerang202.sit | 3ccc43c2115d807f4e724132b1ca7e10521210ac492f2ffce15cfd52632138b7 | 48219 | derived:unar-nr:boomerang202.cpt |
| derived-clipboard_magician.0.64.sit | 3bc1474058aafde2ec818ff6ad3799529d66c1d169ffad3445e51f70989e1f2b | 134144 | derived:unar-nr:clipboardmagician064.sit |
| derived-download-time-calculator.sit | 4d7b9ff7751bf2fc832d965e7cf1a6db247b84d088e7dc8c341b52a02583e4d8 | 79817 | derived:unar-nr:download-time-calculator.hqx |
| derived-es.sit | c0e57316122448c128ab5dcc985ae95fb814c0ac328fea0724563a9cd3bece10 | 2402 | derived:unar-nr:crashsaver.sit |
| derived-extension-to-type-3.txt.sit | a38aee8fbff1c35745aa013da28d901cde04291a18e709921fdc5f1ce252b521 | 8040 | derived:unar-nr:extension-to-type-3.hqx |
| derived-extractpc1.02_Folder.sit | 3d8f51319f0bb86c12cc73d2cfd845d99b5d26f594c233048aa6bab0af337127 | 33239 | derived:unar-nr:extract-pc-102.hqx |
| derived-gotofkey14.cpt | 123a6f97f08d1b6fb3f0630b8deca6918afa19e61accd3a7c45c2945c76181b6 | 3340 | derived:unar-nr:gotofkey14.cpt |
| derived-iPuzzle_v1.0_68k.sit | 840bb3ae4157b3cd0f24cb13d88e3a387c75d1f78f7efea6f023aefea6a6d8b7 | 66114 | derived:unar-nr:ipuzzle-10-68k.hqx |
| derived-inuse-cdev-20.sit | d915fdef6412500c293f0a5e62a9586177ed28cbaadb30b84dd7c370c8178597 | 8882 | derived:unar-nr:inusecdev20.sit |
| derived-keyAhead.cpt | d5200b3c88ef6467bb9d3f80871b8af2b113e1ff36ca1ed56765d411c92f2545 | 863 | derived:unar-nr:keyahead.cpt |
| derived-mWRT17.sea | 8405eca950400a6e127c2d7f827b9f4ff9a656c2050fd18aee8994c5edbe3e73 | 62571 | derived:unar-nr:mwrt17.sea |
| derived-mac.faq-36.sit | 4332e5d32a3e470ba2a7a2b299fcba03f15c6542242533f40774c86ee3f049e7 | 221547 | derived:unar-nr:mac-faq-36.hqx |
| derived-macToVax.sea | b6750bca379b266b3e55fb594243fd54e0311b2f880876e4ffc94597352ba6ac | 41151 | derived:unar-nr:mac-to-vax-hc.hqx |
| derived-macintosh-faq-de.sit | b0d80c5f4ae22693dc3dcfceaaa3571acf76717c008b7c26667956bbddc6af6f | 54015 | derived:unar-nr:macintosh-faq-de.hqx |
| derived-macs_in_mixed_network.txt.sit | c0a714963b327e6d8240deb538f04014d79ef6543a361b6f44256ba7f5c70761 | 10871 | derived:unar-nr:macs-in-mixed-network.hqx |
| derived-macvoglalpha1.cpt | a04ad5e1a82d16e3b1267d08010e780770ab7000d72a1f5148d8ecab6b6cf7a8 | 184229 | derived:unar-nr:macvoglalpha1.cpt |
| derived-messages.1.2.sit | 6ca7017ee1166756387e202ac0dda13e03b7320ae147991cf1f962f3ac21a448 | 25935 | derived:unar-nr:messages12.sit |
| derived-naffs7.sit | 1ffabbaaf3526907456d933f48b391b0c85399513c21b274afa44e3d4f51bfb8 | 8439 | derived:unar-nr:naff.hqx |
| derived-nekoDA.sit | 30860bd9ed630b791da8a7a375be34f75c750d955eddad72ecf239d131d9be3a | 12788 | derived:unar-nr:nekoda.sit |
| derived-nobleape0659src.sit | 0290e854565305c5b07f49de0c4d53b7a4ebb800e08ed799f84caf89cfd8d844 | 193095 | derived:unar-nr:noble-ape-0659-src.hqx |
| derived-orbmazez.cpt | 9e394eac82f83e255098c37275a9e1cad443e7d6c12491104bf6f8dbac167030 | 202914 | derived:unar-nr:orbmazez.cpt |
| derived-playground.sea | 2ec928457440e5983742bd93b2c64cc5201010275b5b039020a8d9a4e9c38637 | 72366 | derived:unar-nr:playground.sea |
| derived-pointingdevice.sit | f42704f2f0f32392586956455754d45cd0b2937e1c44f366f538cbd392dadb19 | 7507 | derived:unar-nr:pointingdevice.sit |
| derived-popper-1.7.tar | cc1e1a08902653bf2885af00e8090f55d977469be9adda4e6391eb667d79caae | 174080 | derived:unar-nr:popper-1.7.tar.Z |
| derived-powercm1.0j.sit | b3c5f02930f70f09e45ead9d6c74d680f3d986a98e5a1cd98f7a1dda4cb03c99 | 11367 | derived:unar-nr:power-cm-10-jp.hqx |
| derived-resforkkiller.sit | 452c74b5d1291dc0dedec7a45211ddb0d19d458bb6fd9d8881f7416db62924d0 | 39781 | derived:unar-nr:resfork-killer-20.hqx |
| derived-seasons_greetings.sit | 8cc2e3f647d6f2c69ef2e655562f98981525994a975af928dbce23551500d6a1 | 77966 | derived:unar-nr:seasons-greetings.hqx |
| derived-set-aux-binary.sit | 12a73926549bc92db884df0449f4e9534069d7f32a9463e7f5c604f58339579c | 3748 | derived:unar-nr:set-aux-binary.hqx |
| derived-somesounds.cpt | 7e5f0bca551a9859ab2b1298a050f1b8222ee7bae5d1dfc946c878b3a684d5d8 | 109294 | derived:unar-nr:somesounds.cpt |
| derived-soundmover1.7.cpt | 24b76d2df67a5295747f2c1c3c60a6020d7c3ff95887030df38a897e21ef69b5 | 89906 | derived:unar-nr:soundmover17.cpt |
| derived-ssaveFKEY.sit | 39618d34be3252421877223fb9b019344eb97844615561a50e911baa76e21537 | 2888 | derived:unar-nr:ssavefkey.sit |
| derived-tads.cpt | ab616d48d594a08d252cd76567b0045e3d8179e992ec42dbcf08581b31de227a | 177084 | derived:unar-nr:tads.cpt |
| derived-tar.sit | ce8b0d8d34b1b1756fee648ddf4aa012009527d835b8752d40243ffeae574e3a | 29780 | derived:unar-nr:tar-40b.hqx |
| derived-tardis.cpt | c345f4c6c716aa975ae23e07407769062eccc5075a944db46c029d741519c32e | 10969 | derived:unar-nr:tardis.cpt |
| derived-tidyitup.sit | 5a0359c8f2543a842c6e130511eee32c44448c95984fde7cd8ed3d38107c76e8 | 77826 | derived:unar-nr:tidyitup.sit |
| derived-ttxt_XTND.sit | 1fa51df300bb345b689ab5adc1037ece46130bc15c91504548628c2b09d527ed | 11941 | derived:unar-nr:teachtext-simpletext-20-xtnd.hqx |
| derived-unarj221.cpt | e3dcfec2a68267bd965ff9a5073c656ed62708857aa99d3c98e4790e04444c13 | 46597 | derived:unar-nr:unarj-221.hqx |
| derived-unshar_1.11_folder.sit | 3a8aa1c616c6df481c1dd82f33ce6ffdc020e714e4f2f89719e377cb1943ad46 | 84532 | derived:unar-nr:unshar-111.hqx |
| derived-uuundo10.sit | f097f514a00fa45d6dbcf5e9dfb5dd5be4d4432b5ebb947280324100ac8f9a85 | 43094 | derived:unar-nr:uu-undo-10.hqx |
| derived-xmasbeeps.sit | b31e9828b2cc11219d63175ad261ce735a1d9cbbe5ae091b190d213963945ed3 | 286224 | derived:unar-nr:xmasbeeps.sit |
| derived-zkanditerm-30.sea | b7968b78fb60b633f08cc51b338a4f417d2b7edc1fb9032a19498c8fc0d4f555 | 110913 | derived:unar-nr:zkanditerm30.sea |
| desea-15.hqx | f6225fb0a7664d54aa43ef69ebbb2825e0f1aa508d46dd0c07587aa00b35c77e | 31998 | http://www.nic.funet.fi/index/info-mac/cmp/desea-15.hqx |
| desea10.sit | 8b3b355277dc6ff4dd3d3e29257a5e8e393c79c2590933a7d018d543e4bb443f | 16529 | http://www.nic.funet.fi/pub/mac/arcers/desea10.sit |
| desktopexpressfix.sit | f638e886ef52f478908b45cf5d20e5099cf0b96bbddb65767597969f8daceaed | 13184 | http://www.nic.funet.fi/pub/mac/appl/desktopexpressfix.sit |
| deskzap131.cpt | 4a1322e073d110ece70903b67c569ca74e7c2f5d40a17f104683161beb14453e | 24704 | http://www.nic.funet.fi/pub/mac/da/deskzap131.cpt |
| dfaultd22.sit | 9a54c17416d677637611b92d37ed5d6bbf30cd77b6715d987c5c93d66387d785 | 43008 | http://www.nic.funet.fi/pub/mac/cp/dfaultd22.sit |
| diamond42demo.sit | de334167fe87e39837cb20beb5fbd2b35f1c30c41d676b6023478828954a89f5 | 25484 | http://www.nic.funet.fi/pub/mac/arcers/diamond42demo.sit |
| diddle.sit | a5635815b0dd11fe73d9770ec18dfd2f7a517bcb545947c95e4386eea7ad1aa4 | 7402 | http://www.nic.funet.fi/pub/mac/fkey/diddle.sit |
| digsim28.cpt | 0eb5a0c4dc05b1bde09a87de80c59022697356a274769763f13ec82c91b869ef | 30848 | http://www.nic.funet.fi/pub/mac/util/digsim28.cpt |
| digsimramcircuit.cpt | 499174402a8c35433bf8247664257909a02c488a2b6284635868fa96156b96c4 | 4608 | http://www.nic.funet.fi/pub/mac/util/digsimramcircuit.cpt |
| disdup_154.sit | c9af2382b01b48c104c50c9f063ffd1d0305a6560a283611f6bc6fb8834443f2 | 14592 | http://www.nic.funet.fi/pub/mac/diskutil/disdup+154.sit |
| diskfit20df.sit | 552687f3d00eed5e8c46c1c1978bb0d1dc2090c3563aa710215f6fc0fea5c46e | 208896 | http://www.nic.funet.fi/pub/mac/util/diskfit20df.sit |
| dl111.sit | be2f8eed1a82acd08b0503a45fcb462b77bfe3733723c9c718ffa8a46d83ca92 | 85376 | http://www.nic.funet.fi/pub/mac/arcers/dl111.sit |
| doc-saver-10.hqx | 5f224c2e576c975e2b1434ce461de28405bf28b17b66a1e83762e368e7f31ef1 | 12329 | http://www.nic.funet.fi/index/info-mac/text/doc-saver-10.hqx |
| document-maker-stack.hqx | 976ca0b3106aeafa386ee26932ed9bbd32dcd7822c65d52b2d26aa219e423dde | 71044 | http://www.nic.funet.fi/index/info-mac/text/document-maker-stack.hqx |
| domino-14.hqx | 18b2aa3289829284f90c42dd0e37d6ef3e27358e02317b73b12d68c0adc75294 | 220280 | http://www.nic.funet.fi/index/info-mac/game/domino-14.hqx |
| down-line-111.hqx | 04fa063aec0af3558434cc0556244da92f79e5decbe01d4e0e85515c0979da12 | 116518 | http://www.nic.funet.fi/index/info-mac/cmp/down-line-111.hqx |
| downer.hqx | e9da6cc4539c26cbe13b2067a9c73e759583470fe7bd25a33f08423be1654d1d | 6220 | http://www.nic.funet.fi/index/info-mac/cmp/downer.hqx |
| download-time-calculator.hqx | 4db76c462c169a9566a8cc8ccbbc3e7383f6b3a4d879fe803c8bc6592e011a23 | 110748 | http://www.nic.funet.fi/index/info-mac/comm/download-time-calculator.hqx |
| dragondicetoo.sit | 9b25f7cc03e8f8396ad3b9bcfcc8d6eb2d6641b9e9ec1aab949b46c79b802172 | 3840 | http://www.nic.funet.fi/pub/mac/da/dragondicetoo.sit |
| drop-text-15.hqx | 4f3e69a593fa19c31a7dbf7b4aa6154c300797267b500400fed495c0318ed381 | 34763 | http://www.nic.funet.fi/index/info-mac/cmp/drop-text-15.hqx |
| dropcheck.sit | 1cd3d7beca26504b929a91a49dd194e00686cc501e5e08f8df61533f5bbbefa1 | 124416 | http://www.nic.funet.fi/pub/mac/cp/dropcheck.sit |
| ds-to-qif-converter.hqx | d40ff4c81bc07fb6d4d911c9d64ee77aefa4394417cbae254ffcd511aeba9a5d | 53304 | http://www.nic.funet.fi/index/info-mac/cmp/ds-to-qif-converter.hqx |
| eagle.sit | 63ddf84f690d512463d09af7a7ec4e1ddef4076916c0fad5be43126547b2eb01 | 28160 | http://www.nic.funet.fi/pub/mac/sound/eagle.sit |
| easy-errors-111.hqx | 6740ec06af102c0df877bb381175315bda17f26929b8e4619777993568d4c823 | 62742 | http://www.nic.funet.fi/index/info-mac/info/easy-errors-111.hqx |
| easy15c.sit | 18341832d6c7d0610ebd2871fdd46729f47f2a3ded332899697e98ac602d6283 | 64947 | http://www.nic.funet.fi/pub/mac/da/easy15c.sit |
| easyfind-32.hqx | f52cf46ee6ee55084b41ed52fa149c5d4dee1c79e0b7a95d8627d483649f23aa | 287703 | http://www.nic.funet.fi/index/info-mac/disk/easyfind-32.hqx |
| education71.cpt | 6d228f0d86edcb1687909a96ae985feba78242ee3d829cecdf21c00962d06725 | 85248 | http://www.nic.funet.fi/pub/mac/appl/education71.cpt |
| empiredemo.sit | 23914f92c3154e337f335b08c7fc75591aca84e2ac36b648a66e07b1fcacb27e | 278528 | http://www.nic.funet.fi/pub/mac/demo/empiredemo.sit |
| eudora12qa.bin | 46a3853abe8cf0b4b815c9c319645f8adf2bc3839f5c9dd35db0bf168099fb00 | 41088 | http://www.nic.funet.fi/pub/mac/comm/eudora12qa.bin |
| export-hc.hqx | cf7e308db72a9b578b83d8154a11c8d641c0534b5be077003c691c6fd9520fd6 | 3127 | http://www.nic.funet.fi/index/info-mac/cmp/export-hc.hqx |
| exprmsword.sit | c9aac4acbfa738939d62bcc2471ed2cccf98d78cddcd4bf4c60d998a63c57c4d | 7346 | http://www.nic.funet.fi/pub/mac/fkey/exprmsword.sit |
| extension-to-type-3.hqx | fa3459e08aa052b72ce08f5100f24f83318c3e24dbabff174c10bb298c75325a | 11911 | http://www.nic.funet.fi/index/info-mac/cmp/extension-to-type-3.hqx |
| extract-pc-102.hqx | 1e3a840f22805c1f1204841e258e99598107f653963a2ccb457258429f3a511f | 45203 | http://www.nic.funet.fi/index/info-mac/cmp/extract-pc-102.hqx |
| extractor-121.hqx | 3b3015df4f8716ed032e5c509ee54e08cffc62cd822a2d6f7435bda091d1cce7 | 26316 | http://www.nic.funet.fi/index/info-mac/cmp/extractor-121.hqx |
| extradas.sit | 7d6484ebeab4a1b3b78aa3744868f476725557007c4e0f90c2b0755b9b33d5ae | 5248 | http://www.nic.funet.fi/pub/mac/da/extradas.sit |
| fastenvelope.sit | de1a1b4e67d4f24e1aa964f0bcbdcb0bfb9097beb87ddd75c4d34bab31fa57c1 | 213248 | http://www.nic.funet.fi/pub/mac/da/fastenvelope.sit |
| fcb_inspector11.sit | bb965514985b8d7fa987cd313c28df02d733cf645c0e0a1ce1ea33da7d2029c4 | 16768 | http://www.nic.funet.fi/pub/mac/cp/fcb_inspector11.sit |
| fi22.cpt | d103bc67a6b0b3a071fe878560c587caf5286e17b965230e90b3dda85be37629 | 48384 | http://www.nic.funet.fi/pub/mac/cp/fi22.cpt |
| findersounds13.sea | 7a15312221788dc67464bf4cea57b10588939851af39f1e32a128e265bb4b13b | 147840 | http://www.nic.funet.fi/pub/mac/sound/findersounds13.sea |
| firefly.hqx | c6dce2dbe65bce3775d3f12f6174a62715e6fda69b73ccb13cfc799c1936d3bb | 75174 | http://www.nic.funet.fi/index/info-mac/game/firefly.hqx |
| firstclassdemo.cpt | 0cfd5001062f36b0295ecf68f741803c3c9716a2c2f8db1753fcd9085b7deedc | 249088 | http://www.nic.funet.fi/pub/mac/demo/firstclassdemo.cpt |
| flashit22b1.cpt | aa2378c5134f8cd849778058f252e15a0c131ec8ecdad035cff7187aa131c51f | 49056 | http://www.nic.funet.fi/pub/mac/cdev/flashit22b1.cpt |
| floating-notes-11.hqx | e7dc8d69806565c3fa8c216c13f0cde76292bdd4bcd12f1e3ac9bc484ebf8b19 | 279989 | http://www.nic.funet.fi/index/info-mac/app/floating-notes-11.hqx |
| fontinfo.sit | 5d8b0e139406ae8bb0d24d419eb149c07645c122e55535a64f1e0cc0076573df | 17891 | http://www.nic.funet.fi/pub/mac/da/fontinfo.sit |
| fractionalwidths.sit | 5de5761a43db7cdb763a0028bdab32635cc1d06969a7f6d18803dec7893a1dea | 2102 | http://www.nic.funet.fi/pub/mac/fkey/fractionalwidths.sit |
| gantt-chart-fmpro-20.hqx | a9745f7e71416c4b536634abc180ff07fd5a1ac3b409926aaa39bc78d3efec07 | 159327 | http://www.nic.funet.fi/index/info-mac/data/gantt-chart-fmpro-20.hqx |
| gnuchess30.cpt | dbddc5465d8487f35ca971452fcd174323eafa7090a37e10f0739b4e865c6519 | 131072 | http://www.nic.funet.fi/pub/mac/games/gnuchess30.cpt |
| gotofkey14.cpt | 3bff0923dea9e99d926c94ac0ea68885d2d52b26c3986704e88e61882de2beb3 | 3584 | http://www.nic.funet.fi/pub/mac/fkey/gotofkey14.cpt |
| graphic-arts-info-hc.hqx | 695101b7d6021e71b23853f13a11f0f8a05319d23b4adc7a012ae2235005fefc | 91611 | http://www.nic.funet.fi/index/info-mac/info/graphic-arts-info-hc.hqx |
| gregsbuttons.cpt | ac1e990b890784c2d7c6fb2f149ed44c3e667ef5df9330ad3ce6b15036dd6f7e | 10112 | http://www.nic.funet.fi/pub/mac/extension/gregsbuttons.cpt |
| grepfile-rename-101.hqx | 96f048fa3e801f257cc05e90ec1633bede1b7e0d95ee7e31baece14064eacc9f | 33292 | http://www.nic.funet.fi/index/info-mac/disk/grepfile-rename-101.hqx |
| guysmacconsultants.sea | 98741a984fb178c14505e9e2182362f8073d94c9b7a7f970729509c0b6aacf78 | 107904 | http://www.nic.funet.fi/pub/mac/demo/guysmacconsultants.sea |
| guysmaccontacts.sea | cd9c56d6bba082c446fac737f0e644664657f5b158f94f910fda7c1a2b91dbab | 114772 | http://www.nic.funet.fi/pub/mac/demo/guysmaccontacts.sea |
| gum-prepress.tar.bz2 | a33425209d9eaf01c3d3b2f6d5c921577871ac91a7781243a50c61dc2c22ee43 | 49109 | https://discmaster.textfiles.com/file/35113/PC%20Plus%20Super%20CD%20No55a%20%28PCP-147A-1-99%29%20%28Disc%201%29%20%281998%29.iso/linux/gimpmanual/GUM_Pre-Press_Calibration_Images.tar.bz2 |
| helium10.sit | aa5c2e4def8a8aeb5b63183ca37b117078f384c41debf01ec0db57751474e898 | 27136 | http://www.nic.funet.fi/pub/mac/cp/helium10.sit |
| hp48-ramosrpl.ship | 6f8926e7d15e18e2990b60848c36cf4290f8087a62f346f172d517a774df7925 | 69079 | derived:cache:specimens/ship/hp48-ramosrpl.ship |
| hqxer-11.hqx | 990bd57e5a8eb156934c1409a0ec42442d95e1bb5b2169ae668398b0d8e59ccb | 50667 | http://www.nic.funet.fi/index/info-mac/cmp/hqxer-11.hqx |
| ibacom-security-10.hqx | a9b7bb3a6af0d2428b8124e10e2540b094ff786f9b96ccad3579b1ccf3ee5c3b | 88263 | http://www.nic.funet.fi/index/info-mac/data/ibacom-security-10.hqx |
| ie111sep.zip | a50ff41a9f41caba6748d369bf0e24589f389077c3c9d0641c578ee79a1e55d0 | 440538 | http://cd.textfiles.com/nopv18/007A/IE111SEP.ZIP |
| im2-DD3.7.7AuxFiles.dd | 07b3024f563fb16ebeb76d841d41526cf38c85cbc43deb800c8e153ad76167e8 | 186856 | https://discmaster.textfiles.com/file/14747/Info-Mac_II_May_1993.to_/Info-Mac%20II%20(May%201993).toast/Utility/DD3.7.7AuxFiles/DD3.7.7AuxFiles.dd |
| indexer-script-10-as.hqx | ffd96e62ff6b3ebc5ad6a498ac5425e9321aa4ea8b89016ef24bb8e8a451caa3 | 19867 | http://www.nic.funet.fi/index/info-mac/disk/indexer-script-10-as.hqx |
| initescape.cpt | 62938966b7bf4b4900422ee70314fbc6f40aeaffdaf685488c5a584b3421a930 | 13952 | http://www.nic.funet.fi/pub/mac/init/initescape.cpt |
| initloader.sit | 202a9f8f3c94c986fc24bfc324496b80f9421abadf3cdfe4cf51fc09e48b1008 | 28928 | http://www.nic.funet.fi/pub/mac/cp/initloader.sit |
| initshare.bin | 7f724cbc42e896010135830050f64f4703880a7d5aeefde70222815283ec2229 | 2700 | http://www.nic.funet.fi/pub/mac/init/initshare.bin |
| insidemacda20demo.sea | 970e9a4a500eef5d3e8eaf642b7f04ba880585cf7ff47f8da3d531b89ba82ecf | 82560 | http://www.nic.funet.fi/pub/mac/da/insidemacda20demo.sea |
| inusecdev20.sit | 0cee0da797e3bd7ec3e66160ef513fee6cd18957375fccc6e451259ceca574ca | 9088 | http://www.nic.funet.fi/pub/mac/cp/inusecdev20.sit |
| ipuzzle-10-68k.hqx | a6e049878770fe0c1531159c80ea4b45fd40e808ace8457a472690ef80dc2071 | 89881 | http://www.nic.funet.fi/index/info-mac/game/ipuzzle-10-68k.hqx |
| jobs-quote.hqx | 2939274269b3b849694883dba4ceb97f9fb1dfdae611a79b20ee7f309abb529d | 33129 | http://www.nic.funet.fi/index/info-mac/gui/jobs-quote.hqx |
| jumpstart14.sit | fa9c6321478cf74db54ea88f258ef4d4bc34a330289bddf75fd475967c54a738 | 34176 | http://www.nic.funet.fi/pub/mac/cp/jumpstart14.sit |
| kermit09863.cpt | cd4b04c4cecb0a33425e229cafa7429295e57bfe800512430c0efcebf042f745 | 145536 | http://www.nic.funet.fi/pub/mac/comm/kermit09863.cpt |
| kermitut9test.bin | cdb283305a8dafb563f948ab0387954d4d5488735ca88ab355c96c02781cb08b | 303744 | http://www.nic.funet.fi/pub/mac/comm/kermitut9test.bin |
| key-graphics.hqx | 7249bd0e80eddbfadbec0b9ee60dfe7d05e364158e20b9dfca9f854c02cc7905 | 6969 | http://www.nic.funet.fi/index/info-mac/font/key-graphics.hqx |
| key-values.hqx | a90350f49f9813382df4909ad3d73227273a0254881052f2259da7ee9ad511b4 | 11155 | http://www.nic.funet.fi/index/info-mac/dev/key-values.hqx |
| keyahead.cpt | 1402154140ce179ca859e6ec9a45c00c2cb0f636406dddcfc87b61ddd605fb1d | 1024 | http://www.nic.funet.fi/pub/mac/init/keyahead.cpt |
| keyboardswitcher193.sit | 4b2b135db689abfc3d96f6eeabc6f917e29a2f9a4877b5cbe9261c787cdfd6c3 | 41472 | http://www.nic.funet.fi/pub/mac/cdev/keyboardswitcher193.sit |
| kysw193.sit | 9ad5e0c3e937d76429e7c871fd46ea91dd870914b9f94a8cde467ef172b9eafb | 41472 | http://www.nic.funet.fi/pub/mac/cp/kysw193.sit |
| laserchase.sit | 3a25c6f02d82d22007c89d27625e354460c255748337b054911840de0c561301 | 25344 | http://www.nic.funet.fi/pub/mac/games/laserchase.sit |
| leemail11.sea | e49f6dd548f5108bbaf61fcd510053364ac53069a40c0cbc6983a2a6e367aef1 | 83072 | http://www.nic.funet.fi/pub/mac/comm/leemail11.sea |
| letter-gothic-egg-0.hqx | 2df19003fcd61691e35a179edfdc7a1d43ecefb0e3ba4f8cdaeb3a03edb84865 | 109974 | http://www.nic.funet.fi/index/info-mac/font/letter-gothic-egg-0.hqx |
| lha-expander-103.hqx | 12dcf9e5cc5a830e24dc5339dd33a483d63322149ef44754652796219193cff0 | 121325 | http://www.nic.funet.fi/index/info-mac/cmp/lha-expander-103.hqx |
| lhasa-amiga122-lh4.lzh | 287586d14f052cb1e128cc87f6277a3da6e88431369e65c815666a67718e065c | 7125 | synthetic:tools/get_lhasa_fixture.py lha_amiga_122/lh4.lzh |
| lhasa-larc333-lz5.lzs | ebacc5d6fa4f35ef4e2ff7176e9867e410e4dfc5922b5bcfb804185954e1ab89 | 8510 | synthetic:tools/get_lhasa_fixture.py larc333/lz5.lzs |
| lhasa-maclha-l1_lh5.lzh | b01b7e8cb3792fd548707edcf0a0d50958534f74518b57bfc119daa186e877f7 | 7094 | synthetic:tools/get_lhasa_fixture.py maclha_224/l1_lh5.lzh |
| lhasa-maclha-l1_subdir.lzh | 8472f224b045e73cc7a888e478c6aed94bcb1fd1d7f84d5848ebeba73e42a699 | 316 | synthetic:tools/get_lhasa_fixture.py maclha_224/l1_subdir.lzh |
| lhasa-maclha-l2_lh1.lzh | 94d978ddc8256682428b77646ecbdbd51bc871db59d92b63a225c98ccf1a6fde | 7290 | synthetic:tools/get_lhasa_fixture.py maclha_224/l2_lh1.lzh |
| lhasa-os2_208-h3_lh5.lzh | d980d1ddc47323fc860b0fb7829d72ce26afbe1f3f59f89e52f0eda54f425212 | 7075 | synthetic:tools/get_lhasa_fixture.py lha_os2_208/h3_lh5.lzh |
| lhasa-unix114i-h2_lh7.lzh | 9583432d69fe54dc705b87144a4f7a638f4df5843a0e79e769d962680b5a0d5c | 6884 | synthetic:tools/get_lhasa_fixture.py lha_unix114i/h2_lh7.lzh |
| libarchive-zip-mac-metadata.zip | c64dcbffe3b6edf6545d5be088d3aa455e577c6883b20a205ee0976eef6e2a78 | 615 | https://raw.githubusercontent.com/libarchive/libarchive/v3.7.4/libarchive/test/test_read_format_zip_mac_metadata.zip.uu |
| library-isbn-barcoder-101.hqx | 0d08b1afe726ec2240c873a9801530143779c8cbc1b567f5f97c3ef0eab7ed21 | 274040 | http://www.nic.funet.fi/index/info-mac/sci/library-isbn-barcoder-101.hqx |
| life_v1_0.cpt | a142d55e1153054d207a7dc6792c01ebf1d287cd0c125a2169af8cb45f6c4574 | 45394 | http://www.nic.funet.fi/pub/mac/games/life_v1_0.cpt |
| lingo-library-15.hqx | f87c994cb8b922d9e5db71a5e81ededfe9e9eef51cb98d43ca012b39de7243b5 | 205025 | http://www.nic.funet.fi/index/info-mac/dev/lingo-library-15.hqx |
| lipservice.bin | d7dc62df831ee68cbc0d3e5a628bc1fc500e8a802b1871800fd2a25ab4e4d843 | 6997 | http://www.nic.funet.fi/pub/mac/cdev/lipservice.bin |
| look-mom-no-hands-151.hqx | e2c3f93fd25b06fbfc6772d6dbd70f3a0df31cced8991518921200f5f085c9ea | 97619 | http://www.nic.funet.fi/index/info-mac/gui/look-mom-no-hands-151.hqx |
| lzwres.sit | 9f44e4f121aa03ef14d287235474c8f85c05f051dd15a05124856da59d0256ac | 16555 | http://www.nic.funet.fi/pub/mac/arcers/lzwres.sit |
| mac-binary-101.hqx | 4ca78281bde038438235cce1a7b092b9bad34f5a9edaefea1b55526b4771fe2a | 27556 | http://www.nic.funet.fi/index/info-mac/cmp/mac-binary-101.hqx |
| mac-binary-ii-plus-101.hqx | 0d7fa139de008535f2ec106ea1a5db0c1beb33da551b1f300e01915a7e8a9d9e | 25683 | http://www.nic.funet.fi/index/info-mac/cmp/mac-binary-ii-plus-101.hqx |
| mac-cpio-02.hqx | 14523a7483cab0652fdb512f93a146b3756ebb8b8903ee1b8ff1fea8a5ad500d | 25154 | http://www.nic.funet.fi/index/info-mac/cmp/mac-cpio-02.hqx |
| mac-easter-eggs-12.hqx | 30c5a7de798163b64acab0fce83dd9f3c269bbd92504771408d4c5d92464ac3a | 154303 | http://www.nic.funet.fi/index/info-mac/info/mac-easter-eggs-12.hqx |
| mac-encrypt-20.hqx | 5acfbd2e527b2a4404b4bb6079fa426c794114127885382429fe022c75b07581 | 44082 | http://www.nic.funet.fi/index/info-mac/cmp/mac-encrypt-20.hqx |
| mac-error-codes-de.hqx | 36203e9742773b4eaea42735cfa65305bff3ddd23d6287ff5969303f6faccf8f | 74942 | http://www.nic.funet.fi/index/info-mac/info/mac-error-codes-de.hqx |
| mac-errors-20.hqx | 43c96ecc737a27592df5ecc4b232b4d8639fc8e10f4a39a3968f303744813bb7 | 59889 | http://www.nic.funet.fi/index/info-mac/info/mac-errors-20.hqx |
| mac-faq-36.hqx | dd022672d9330cd796f5d7b8ea0bc3ee05ea76a35ab289d3044aa2973b0e2501 | 301633 | http://www.nic.funet.fi/index/info-mac/info/mac-faq-36.hqx |
| mac-rot13.hqx | 7f7c3b0c634ac8b0bced9eddbcb26dfb12802c78fadc026c931a4b001e1c6ad7 | 4731 | http://www.nic.funet.fi/index/info-mac/cmp/mac-rot13.hqx |
| mac-storage-faq.hqx | 9ff5c7b42f6876c8b7d6cbc632b2f4f3380d9cf27d912e02c37a11a1cb60bf0a | 59837 | http://www.nic.funet.fi/index/info-mac/info/mac-storage-faq.hqx |
| mac-to-vax-hc.hqx | e48aee5958d394457a7c1206dc76536809addd38be0cf5df8cb7853377fa3086 | 73136 | http://www.nic.funet.fi/index/info-mac/cmp/mac-to-vax-hc.hqx |
| mac-to-vga-adapters-10.hqx | 3f57a44bccbc9ecafe0297b3a3348210cdfb65defc05cf2f57c652214fbe6b1d | 7428 | http://www.nic.funet.fi/index/info-mac/info/mac-to-vga-adapters-10.hqx |
| mac-unrar-11.hqx | da871f94ff89013dfca782ee002dfe529ba96d915b6dbbd47fece8c982de98c8 | 108437 | http://www.nic.funet.fi/index/info-mac/cmp/mac-unrar-11.hqx |
| mac-uucode-105.hqx | d1846267417975cd6ffefa45ac8f78f9a79c8fec88936c57616ac0aa614fc55b | 28084 | http://www.nic.funet.fi/index/info-mac/cmp/mac-uucode-105.hqx |
| macaclock101.sit | 088546f3dbb374f264daf8e3184561101ea9b9fdb9c0c3950a466030081ffb51 | 22656 | http://www.nic.funet.fi/pub/mac/util/macaclock101.sit |
| macascii.sit | c0916f46a63d95d71dabbf3a782d989ef9f7ed56e89ba7c07ce52712a6292aa8 | 35159 | http://www.nic.funet.fi/pub/mac/da/macascii.sit |
| macburger-helper.hqx | 88c352166ca730b5c3aaa763b0a4ef0a5323150d40db34bcb980f0f84c1a5a47 | 306651 | http://www.nic.funet.fi/index/info-mac/art/macburger-helper.hqx |
| macgzip.hqx | fdf2e87dd961fe972f3c788e9b1f29b566b8daaa7b1e5d91294b4797e9d6cd78 | 6509 | http://www.nic.funet.fi/index/info-mac/cmp/macgzip.hqx |
| macintosh-faq-de.hqx | 500cb8b6dd78e85e212ac214e2b55e6e9dc4c59dac90883056a308fe12185f81 | 73944 | http://www.nic.funet.fi/index/info-mac/info/macintosh-faq-de.hqx |
| mackermitn2a.sea | 02746a01386d2dcd24580a89ea87cadc49aef2e6fc78e12e4ffb49880fa0fc56 | 232448 | http://www.nic.funet.fi/pub/mac/comm/mackermitn2a.sea |
| maclha200.sit | 8b3e35f2178869044b916ce224a630e9700c60a44075b297f2290d8ef8d6de28 | 51968 | http://www.nic.funet.fi/pub/mac/arcers/maclha200.sit |
| maclights10a1.cpt | 2d2eadff27ed8e8d7c8818c4bb1e68cbb923a77df9331ecb59ad6914bd41bcdf | 12928 | http://www.nic.funet.fi/pub/mac/cp/maclights10a1.cpt |
| macmeter.sit | b6d793c7840b0842fc1980732737946311b64fa302b41c23eee0c32f28d88f4e | 49285 | http://www.nic.funet.fi/pub/mac/da/macmeter.sit |
| macos-perm-list-101.hqx | e504af6eb4a58d2d5e1fa3b8dc948180f0b7362306f66f37715821a145ddce5a | 12239 | http://www.nic.funet.fi/index/info-mac/comm/macos-perm-list-101.hqx |
| macpass390.sea | 7538d57f9f674ce6eda6d7c251c04cea83de52bf9cb8ea3648eee856e616d84c | 166400 | http://www.nic.funet.fi/pub/mac/cp/macpass390.sea |
| macpostclient10b6sw.cpt | 959ef166d16dc01daf51bd2e53cba66adb46d7ad8e95366ff8250604f30674e3 | 150272 | http://www.nic.funet.fi/pub/mac/comm/macpostclient10b6sw.cpt |
| macpostclient10b6us.cpt | 47c0e0f7176ba209f323051e45461dd53e96d305b11d73db9b215b6da4a7f19e | 171392 | http://www.nic.funet.fi/pub/mac/comm/macpostclient10b6us.cpt |
| macpostmanager10b1.sit | 2354011d3cb0896469015a30876f67949feb5f48ea69f491dd75e60f110907d5 | 71424 | http://www.nic.funet.fi/pub/mac/comm/macpostmanager10b1.sit |
| macpostserver10b6.cpt | d105d1ba00b62a04ea01f273d1831498d99adcee0713b2d1c84e9843142e35a5 | 216320 | http://www.nic.funet.fi/pub/mac/comm/macpostserver10b6.cpt |
| macs-in-mixed-network.hqx | 69b42734f83546dab2e76a9f733207c814013a048bf4f12b9ffc7bffff019df1 | 16140 | http://www.nic.funet.fi/index/info-mac/info/macs-in-mixed-network.hqx |
| macsoundtracker.cpt | dab608c08f5da1ea8876b6a3524fa19567f5fc1e5544fed0decce330314e2644 | 97408 | http://www.nic.funet.fi/pub/mac/sound/macsoundtracker.cpt |
| macvoglalpha1.cpt | f6fa4d8e535b50dd4e132c7c8b670e98a741741a808834cdd1bd39a22e3d418d | 184448 | http://www.nic.funet.fi/pub/mac/source/macvoglalpha1.cpt |
| macweek-index-93.hqx | 8f9d2c339796af721d93e1e7e6523efaa5d958ecf5ac57bf475e07079f18811c | 105638 | http://www.nic.funet.fi/index/info-mac/info/macweek-index-93.hqx |
| macweek-reviews-93.hqx | 6cd9591e415e7ce2aaf6391da7828a32dc8bdbc4f46e486aa8f7c8fa0aed9be9 | 9037 | http://www.nic.funet.fi/index/info-mac/info/macweek-reviews-93.hqx |
| macwoof12.cpt | 0d18c27620680be6ce947b899f82c294da692a6b7a51d6c22f4fd7144c34cf34 | 175232 | http://www.nic.funet.fi/pub/mac/comm/macwoof12.cpt |
| maczoo-21.hqx | 1777a4c9bbd8d4cddaf9294899fbfc7e8eb6fab7f1eb954f7bde6d9cb43c0079 | 85553 | http://www.nic.funet.fi/index/info-mac/cmp/maczoo-21.hqx |
| made-asdg-both.001 | ea3f8d208eecc4ba90f4ec13da2fd22b3daacd2f286c4cf6d7a11d6dccde61f4 | 12288 | derived:cache:specimens/splitters/fixtures/made-asdg-both.001 |
| made-asdg-both.002 | 2302641c3f431e8266167757aa4a6a3a8124d547b119ac1df71725d0987356bc | 12288 | derived:cache:specimens/splitters/fixtures/made-asdg-both.002 |
| made-asdg-both.003 | bc565de3fc735ad53809a08342851d75bd78f34bf53c55d124c2611d6334f570 | 12288 | derived:cache:specimens/splitters/fixtures/made-asdg-both.003 |
| made-asdg-both.004 | 51460a179b04b0f1bdbd55285c3a12cfb28e7c2647139a0304e25438b01bfa6d | 12288 | derived:cache:specimens/splitters/fixtures/made-asdg-both.004 |
| made-asdg-both.005 | 04ec4c053bdc58efc22c3b5e260e818a70f7b4d00b7dc469d1755a7fd38d00cf | 6574 | derived:cache:specimens/splitters/fixtures/made-asdg-both.005 |
| made-asdg-data.001 | 3b3e9b69b2cceae18dcf9a6d4f24f880d0d8de73a500ef95a54118873a906c16 | 20480 | derived:cache:specimens/splitters/fixtures/made-asdg-data.001 |
| made-asdg-data.002 | 4c694b1c2a565a2a291722cea56eef91ba928c527ffec7e8aeec460c4d01c1c0 | 19088 | derived:cache:specimens/splitters/fixtures/made-asdg-data.002 |
| made-asdg-long.001 | e00f842b8518a2bd5f4ac6b4090626843c22b766b63365cdbf8eee66ec209996 | 8192 | derived:cache:specimens/splitters/fixtures/made-asdg-long.001 |
| made-asdg-long.002 | 7fdb0bf93ea858aaf97ece4bd8ace0ae60e6b1f3afdb8d41bc04e4287ccf8c9c | 9216 | derived:cache:specimens/splitters/fixtures/made-asdg-long.002 |
| made-asdg-long.003 | 65f336477e52cb7415546c7963e42f6ea3a8e6748a31bee0bc436760caf67d70 | 5086 | derived:cache:specimens/splitters/fixtures/made-asdg-long.003 |
| made-diamond-compact.dia | b10a415847e8fc031d82f66f438a6b655a9ee4514eb398e33f62e761f024416e | 62502 | derived:cache:specimens/diamond/fixtures/made-diamond-compact.dia |
| made-diamond-disk1.dia | 9ebabb101d627d67628fea4c30290475324488f748b59afc93a66c97443cc0d4 | 786505 | derived:cache:specimens/diamond/fixtures/made-diamond-disk1.dia |
| made-diamond-disk2.dia | ab160c665558876d47508c50ac532cf6182aaf42428eee53d5063f4143517e3f | 117118 | derived:cache:specimens/diamond/fixtures/made-diamond-disk2.dia |
| made-diamond-exact.dia | 8398c103dbcac88f6bd6c060b5c7bf043e0c84c0f2eaceb0e6a1bac4f6d43ba9 | 13949 | derived:cache:specimens/diamond/fixtures/made-diamond-exact.dia |
| made-diamond-fast.dia | 5e65477f338a108d7fb1ead9cfb42289a7b9add6e11ab082bbb65c137b447525 | 64327 | derived:cache:specimens/diamond/fixtures/made-diamond-fast.dia |
| made-diamond-lone.dia | 41ac9e27ded128765f61d5e0f8f9e18ae763a04565e9e3d67da057f13662914b | 756 | derived:cache:specimens/diamond/fixtures/made-diamond-lone.dia |
| made-diamond-medium.dia | 40264eebb4fe1438fff4d37368a887354fc738e3115200fe6ccc10c2813caef9 | 62989 | derived:cache:specimens/diamond/fixtures/made-diamond-medium.dia |
| made-diamond-nested.dia | a584ca51a0bad27dc06bd2a5d1f0305549e570d9202ba242d2c658c536aca673 | 47045 | derived:cache:specimens/diamond/fixtures/made-diamond-nested.dia |
| made-diamond-password.dia | 01dbbe7d0b422ef752cb124e174a48776e5dd88d2d9d30edd763a092bd684d80 | 62502 | derived:cache:specimens/diamond/fixtures/made-diamond-password.dia |
| made-diamond-stored.dia | 9ffdf19124185e103d33d27955320a5de1b0ed8eaadc725bcf33dd81c724d0e3 | 138875 | derived:cache:specimens/diamond/fixtures/made-diamond-stored.dia |
| amish.rar | 9e8b4fb7c74ffcda12bde5672688ef0f0ea8f04cd2d4551416f098124aeded91 | 116943 | http://discmaster.textfiles.com/file/5699/BBS%231.iso/for-win/amish.rar |
| fhn120.exe | cd9cb5d38185871939c55d55d7ee1cf3ae5bd50e091ddc54464bc586f4744dbd | 107872 | http://discmaster.textfiles.com/file/2455/Shareware%20Extravaganza%208%20%28Most%20Significant%20Bits%29%20%28Disc%201%29.iso/bbsdoor/fhn120.zip/FHN120.EXE |
| gifinfo.rar | 938fb65372bbf991a3f5087bcf3409aa8765220193825d5925968b2ee9fd0e59 | 27796 | http://discmaster.textfiles.com/file/1513/ratsnest1.iso/prgmming/stuff/gifinfo.rar |
| made-maccompress-own.bin | da03ae68a27a88a4c1f585ea9eff1f1157aa138ee8b2b2697306a60717f58462 | 2688 | derived:cache:specimens/maccompress/made-maccompress-own.bin |
| made-maccompress-text.bin | b758d5261f049af9e5232b8b56bc81612fede35fd5b9c51c694b80776359b5be | 2432 | derived:cache:specimens/maccompress/made-maccompress-text.bin |
| made-maccompress-unix.bin | 042d21ffc7cc55cf3764b85a00330ae62132dd33cc672257298034c747ddcf4c | 4096 | derived:cache:specimens/maccompress/made-maccompress-unix.bin |
| made-macrar-box.rar | db5ad8760da7bcba0c27a3d5731b17fd9e1011c9075853394fd282f537e2b6fb | 816 | derived:cache:specimens/rar/fixtures/made-macrar-box.rar |
| made-macrar-crypt.rar | 064c0a50b5a2e8e8095075af72256a103c26e467c28e0e33d9116a1e38b2b4f4 | 958 | derived:cache:specimens/rar/fixtures/made-macrar-crypt.rar |
| made-macrar-macbin.rar | bbade3c81af82ea5622498837de7422e75e1a10fd0258bb8d93c2531b55bad87 | 968 | derived:cache:specimens/rar/fixtures/made-macrar-macbin.rar |
| made-macrar-sfx.exe | 0499f0c4c3b26bcd31c024bdcb96c66509d1cae16fed2300f87efc001d04a8d0 | 72093 | derived:cache:specimens/rar/fixtures/made-macrar-sfx.exe |
| made-macrar-solidmm.rar | dad3a058de8f01645cba0efd93bf5879b3c2162cef279356e2dde55c085fad49 | 47251 | derived:cache:specimens/rar/fixtures/made-macrar-solidmm.rar |
| made-macrar-split.rar | e712533592a58daa138725093f1be7082f175798bf8b07487e01b379c201e1e5 | 925 | derived:cache:specimens/rar/fixtures/made-macrar-split.rar |
| made-rar151-crypt.rar | 7ba71e279c6e31e386369154f6d98c9f07c1dac7cf3fa8eeee6c168b8f8ebba6 | 24846 | derived:cache:specimens/rar/fixtures/made-rar151-crypt.rar |
| made-rar151-good.rar | 8129ad12b85ed362b7bce0aac96b361e792f4e88ffa67c2ae1c13d2736a8d354 | 72225 | derived:cache:specimens/rar/fixtures/made-rar151-good.rar |
| made-rar151-sfxvol.exe | b24261794cf9ae39df33aa0f0ffdc38e19f623eb2ab3d12ed22c626bc2f1cea6 | 20000 | derived:cache:specimens/rar/fixtures/made-rar151-sfxvol.exe |
| made-rar151-sfxvol.r00 | 4d6e0ea98cf381a5be575e3ee8303538ba2608a309b5d178da6fc31f30b95d47 | 20000 | derived:cache:specimens/rar/fixtures/made-rar151-sfxvol.r00 |
| made-rar151-sfxvol.r01 | 3028d14994d2c2aa1165caf3320962638580f9837e283a03f9aa9086e3cc0f7f | 20000 | derived:cache:specimens/rar/fixtures/made-rar151-sfxvol.r01 |
| made-rar151-sfxvol.r02 | b63fad25b7374b8f226a43bb3e0f0626a5dd3747b13ee2d0590246252b50b80c | 19852 | derived:cache:specimens/rar/fixtures/made-rar151-sfxvol.r02 |
| made-rar151-solidcrypt.rar | 834d354c6b1bd5fcf29ee8d02f340ead914f6f68050cd014d865fc158741a49d | 72357 | derived:cache:specimens/rar/fixtures/made-rar151-solidcrypt.rar |
| made-rar151-vol.r00 | 997a9b9acd9a31f046f0433e6dfcc28b2c141234e44da3d9b9a0069480f4acec | 20000 | derived:cache:specimens/rar/fixtures/made-rar151-vol.r00 |
| made-rar151-vol.r01 | 414a5c4f517d84f8efd9488bc548cb04021e02218ed14165df396a872c79178d | 20000 | derived:cache:specimens/rar/fixtures/made-rar151-vol.r01 |
| made-rar151-vol.r02 | 9023796ffd6040a35438b67d20c94f50fdaea46a7f08a8388ff191d6231af06b | 12385 | derived:cache:specimens/rar/fixtures/made-rar151-vol.r02 |
| made-rar151-vol.rar | 266b3adc42a29c007319ef84c0f5b1f0ce136e44b09b4d259e814803f3502e0e | 20000 | derived:cache:specimens/rar/fixtures/made-rar151-vol.rar |
| made-rar14-cmt.rar | 82f229788359b38461094ced6a2fa36902a77b14842638760ae73f387e234b35 | 314 | derived:cache:specimens/rar/fixtures/made-rar14-cmt.rar |
| made-rar14-notes.rar | 15ff82c9a7c11fbda04f20f0cae2794d6997d663142f5fa458b47268491d2f51 | 211 | derived:cache:specimens/rar/fixtures/made-rar14-notes.rar |
| made-rar151-notes.rar | f3c94b0f5b1925cda75883dcd404b9232f19e5cad1cbf19bd81e1bd437af42a2 | 439 | derived:cache:specimens/rar/fixtures/made-rar151-notes.rar |
| made-rar204-notes.rar | fb99a0938a5dcb238d58048ae89d5774ae707fdd88cdadfdb19d1d44189a6218 | 460 | derived:cache:specimens/rar/fixtures/made-rar204-notes.rar |
| made-macrar-fold.rar | 86148f9d4900db78d2909392eba238ae6e39eb528cb896c5e4a5f962cccb8a76 | 923 | derived:cache:specimens/rar/fixtures/made-macrar-fold.rar |
| made-r3-notes.rar | 6e9aac09eec07ec615ee8c38d589efa1cc949d30312aa15f4be3279a7cef3771 | 364 | derived:cache:specimens/rar3/fixtures/made-r3-notes.rar |
| made-r3-notesppm.rar | f6c43bdc466464483044ae8a54cbaf49d48475b37c5da1c2876570fb3a536775 | 13442 | derived:cache:specimens/rar3/fixtures/made-r3-notesppm.rar |
| made-r3-pwuni.rar | 1240074eb5b73c958f883dbcf35eec1ea799afa6ca77d8f1f253a02def0b8281 | 124 | derived:cache:specimens/rar3/fixtures/made-r3-pwuni.rar |
| made-r5-hard.rar | 192f368a3b2857c8023cb1da2ab89f503795d4ed81274e192b8ecc760ea889e5 | 20308 | derived:cache:specimens/rar3/fixtures/made-r5-hard.rar |
| made-r5-pwuni.rar | d8cf754e6ab893321630bdf45135495e35210f95c9026d8c069c025738054869 | 270 | derived:cache:specimens/rar3/fixtures/made-r5-pwuni.rar |
| made-r7-twins.rar | a49972f887695b4f01e136d066f3d6a87f5b734d1817494c3aa5e2b32e8637b5 | 10405 | derived:cache:specimens/rar3/fixtures/made-r7-twins.rar |
| made-r7-twinshp.rar | 5552be85195ccad606d54af223fa972dea04c156c69d6693beaca6bdf111584c | 11326 | derived:cache:specimens/rar3/fixtures/made-r7-twinshp.rar |
| made-rar14-pwdos.rar | 3ba5eb3f895ad04f0c6e56ae764cc954a7d0977bda65f894627673413a2f930a | 65 | derived:cache:specimens/rar/fixtures/made-rar14-pwdos.rar |
| made-rar151-pwdos.rar | d8b4a34979d9145e137409c263b52fdb9a1b2130d4c3874ae83a3a8cbf3379a0 | 89 | derived:cache:specimens/rar/fixtures/made-rar151-pwdos.rar |
| made-rar204-pwdos.rar | 9fd89946df2b54bfb6e7a0c9105ed0e23a0ea04c890a4abe23b45cf823ffe505 | 107 | derived:cache:specimens/rar/fixtures/made-rar204-pwdos.rar |
| made-r3-notessolid.rar | 10bbde310750e03605d9cd2f3f169432246bd478ea6cba3cef90b90aa482ae6b | 339 | derived:cache:specimens/rar3/fixtures/made-r3-notessolid.rar |
| made-r3-notesvol.part1.rar | 7a661fb3deaebaa54263ff5d061e4a70b3c17f32cb36e3d828a357cdcb72069d | 2580 | derived:cache:specimens/rar3/fixtures/made-r3-notesvol.part1.rar |
| made-r3-notesvol.part2.rar | df93af9b0ee7b8c43f6323ecd8b7f6a066911d02406f14705e9d8543ba8d925c | 2500 | derived:cache:specimens/rar3/fixtures/made-r3-notesvol.part2.rar |
| made-r3-notesvol.part3.rar | 4745e7513bbf2e0354ec25e5eda4bebb20c0e9058c05073776ca219f6b3370d7 | 1618 | derived:cache:specimens/rar3/fixtures/made-r3-notesvol.part3.rar |
| made-r3-notesstored.rar | 24c2a131354e6dcd1ff953be41afbbb765e3f9b3a83ea873574f791879e98ddf | 1104 | derived:cache:specimens/rar3/fixtures/made-r3-notesstored.rar |
| made-r3-notesuni.rar | 6f66684f47d6a91e2cfe689502b7ea8576e879e59937f773f24f99ef1649aeb0 | 240 | derived:cache:specimens/rar3/fixtures/made-r3-notesuni.rar |
| made-r3-noteshp.rar | ee5251b231d0b8ff9f1d01cbdb0f16008495b4f6c41b4d627c6ccd4602ee25e2 | 420 | derived:cache:specimens/rar3/fixtures/made-r3-noteshp.rar |
| made-r3-cmthp.rar | 5ace1fd58c816ddf2e9f145497c259e622a596398546014d9471a1b618c9c366 | 252 | derived:cache:specimens/rar3/fixtures/made-r3-cmthp.rar |
| made-r5-cmtuni.rar | 469063b64c8b471dd83ac45c46594d26a1e49b50b48688b19c09d6b8601dea50 | 146 | derived:cache:specimens/rar3/fixtures/made-r5-cmtuni.rar |
| made-r5-cmthp.rar | 526812b45c1ddb6baa5fffd998779752e87482623289ed811de8f247be5436f9 | 382 | derived:cache:specimens/rar3/fixtures/made-r5-cmthp.rar |
| made-r3-times.rar | b979ddb1e5d25d5c7d270c19d68aa2db73fb2a81814ec1bf3c024121668e0c80 | 116 | derived:cache:specimens/rar3/fixtures/made-r3-times.rar |
| made-r7-times.rar | 78efcce2f69f84fac6db6c2079af9c69c8c6a91ad95f1467c6af3ca527682302 | 108 | derived:cache:specimens/rar3/fixtures/made-r7-times.rar |
| made-r5-times.rar | abf36d6946227b374b8c8145f685a8aa8cd632e29c94c256dfbc91ef61a4ea24 | 124 | derived:cache:specimens/rar3/fixtures/made-r5-times.rar |
| made-r3-small.rar | 5ba905bebe955f0a04de046a0880e3b32208c0ed2afb4f184c1d598b98dbc6ad | 7925 | derived:cache:specimens/rar3/fixtures/made-r3-small.rar |
| made-r3-text.rar | 5370a91ba9c595480a81ecb797c3a0a2b4eb1c9f4cdd04a2f7bc1b37ff7fb211 | 1848 | derived:cache:specimens/rar3/fixtures/made-r3-text.rar |
| made-r3-two.rar | 5cbe6bab591f381bb431fbfa49c7a67745e715e91041faa1fd500af944e55917 | 82651 | derived:cache:specimens/rar3/fixtures/made-r3-two.rar |
| made-r3-ia64.rar | 5ae4c32986c67787a44bfd2c07a9daf430168f3bf6f96481edec7bf35fe96c34 | 90516 | derived:cache:specimens/rar3/fixtures/made-r3-ia64.rar |
| made-r3-rgb.rar | 24cfe5c76989e38ea8d6a472062a10eb4e8a5362440e6b4616f3b09421cbfd6a | 109580 | derived:cache:specimens/rar3/fixtures/made-r3-rgb.rar |
| made-r3-ppm.rar | 45f4136f0122bd7f1bade246ab4b51d6df91243182693a842076f9cc163abe8c | 82561 | derived:cache:specimens/rar3/fixtures/made-r3-ppm.rar |
| made-r3-hp.rar | 71b0ce504f70311156503f5d0f8fc769affeb9f3e7946c074d992fabf21bf16d | 51892 | derived:cache:specimens/rar3/fixtures/made-r3-hp.rar |
| made-r3-vol.part1.rar | 19a0b4eb5196cf037f72c1f55e1a6d0e23ea9e54548ca110a21470865793591e | 61440 | derived:cache:specimens/rar3/fixtures/made-r3-vol.part1.rar |
| made-r3-vol.part2.rar | 45b09a14d2b12d039db8fc9589525d2d0d98e3751d75929b22cd9e94632e5404 | 61440 | derived:cache:specimens/rar3/fixtures/made-r3-vol.part2.rar |
| made-r3-vol.part3.rar | 8e078e437428d4f5617471bf5cad40a9467fc609cae33cec074bab7984df5036 | 20274 | derived:cache:specimens/rar3/fixtures/made-r3-vol.part3.rar |
| made-r5-small.rar | 9068440392e781b5d1a5a1742369ad76affde1f78c3e184be4039295fa10c087 | 7596 | derived:cache:specimens/rar3/fixtures/made-r5-small.rar |
| made-r5-solid.rar | 40ef1b8ab3a42247084224659ee6b2a40cbc8e351d4210d2a59e9e5e487a649a | 137667 | derived:cache:specimens/rar3/fixtures/made-r5-solid.rar |
| made-r5-blake.rar | 6261c4f4a8e153eacea7bfcf101cccee5bb4848ef2a36175b75175214955791c | 91439 | derived:cache:specimens/rar3/fixtures/made-r5-blake.rar |
| made-r5-hp.rar | 2675d1496ba83528ba514b8196a7ecba12a8a20c0fc2f6f0171145134f94ca26 | 46718 | derived:cache:specimens/rar3/fixtures/made-r5-hp.rar |
| made-r5-vol.part1.rar | b41a2d48f8beb4ede5cf6affa8b0ca179c494f002bcc12eb7bfbfc738c54b3ad | 61440 | derived:cache:specimens/rar3/fixtures/made-r5-vol.part1.rar |
| made-r5-vol.part2.rar | 11955ea63ce1e6bcb342c276229563aaca8b32f0ef371e6e853868fa2b9968a3 | 61440 | derived:cache:specimens/rar3/fixtures/made-r5-vol.part2.rar |
| made-r5-vol.part3.rar | 9435643c403613767f32184a2e027bc4d3377dba9ff479b397bf829fa6382f18 | 13829 | derived:cache:specimens/rar3/fixtures/made-r5-vol.part3.rar |
| made-parer-both.mti | 178622013e7dedf881664adcaec4b108916c93bda0fff6d6624b7f51714edd89 | 2147 | derived:cache:specimens/the-parer/fixtures/made-parer-both.mti |
| made-parer-codes.mti | c67100bade88c588c0d993c32628e81ba55c014f720f3eb45e459049d43b35a1 | 12595 | derived:cache:specimens/the-parer/fixtures/made-parer-codes.mti |
| made-parer-library.mtl | 0b782c495d34da802cca0b5c534ea759b09386b4525bc94afa7c903fe4cb2b5f | 15461 | derived:cache:specimens/the-parer/fixtures/made-parer-library.mtl |
| made-parer-mixed.mtl | 149ab3a12560f7758f770db92f91737d0e0b7058833a9a35e9876442dfdf7ca7 | 4052 | derived:cache:specimens/the-parer/fixtures/made-parer-mixed.mtl |
| made-parer-rsrc.mti | 80b259f009177c5ffa67efd0dc9ee086e4edea02d11f05c39ae384b314a35be0 | 703 | derived:cache:specimens/the-parer/fixtures/made-parer-rsrc.mti |
| made-splitit-both.1 | e307e9770e20afb27449d39f6d1f65cbe76a77375ddf0b523abf2deee9c6ffd4 | 12000 | derived:cache:specimens/splitters/fixtures/made-splitit-both.1 |
| made-splitit-both.2 | 3d6ced496680742613baedbcd098e1d83824416a91c9854d0830df05d9fa04fb | 12000 | derived:cache:specimens/splitters/fixtures/made-splitit-both.2 |
| made-splitit-both.3 | 144b03a0aeb8dbbcb16ce5472896c7beb380c3399323bccac10578fb22f4f40b | 12000 | derived:cache:specimens/splitters/fixtures/made-splitit-both.3 |
| made-splitit-both.4 | 76670a2e125441cbab2d00abb614ac9c493af84a35859995cfc4265d03524323 | 12000 | derived:cache:specimens/splitters/fixtures/made-splitit-both.4 |
| made-splitit-both.5 | acb0159be7a4950ee21841b483095e106f0166549ca7c307c4b2af523aee6cb0 | 7030 | derived:cache:specimens/splitters/fixtures/made-splitit-both.5 |
| made-splitit-data.1 | 8f9436e5278b6663174f2872fb58e1ff9928f1a3e792c16d3d2001dd1e3ec5a1 | 19650 | derived:cache:specimens/splitters/fixtures/made-splitit-data.1 |
| made-splitit-data.2 | 79211d9726b9f6d5f0fd5cb6944f29400e4c1322be6c98e6e4dfe406424c146a | 19650 | derived:cache:specimens/splitters/fixtures/made-splitit-data.2 |
| made-splitit-data.3 | 583c7dfb7b3055d99465544032a571e10a134b1b6f769422bbb71fd7fa167a5d | 2 | derived:cache:specimens/splitters/fixtures/made-splitit-data.3 |
| made-splitit-long.1 | 0fdcfbbb4714cf703cd887ae49a9e4869b8ec3a201db3b6e14dd65b611031b6b | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.1 |
| made-splitit-long.10 | a53a354f592af5f6cffc5a4f9a396cc3fcd4d4e64ec4709c748f2310b10b2741 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.10 |
| made-splitit-long.11 | 8d07bb107598c72c63cc71d5ffc81986a04345dfd6abb72cb53f8f6595a53a24 | 1039 | derived:cache:specimens/splitters/fixtures/made-splitit-long.11 |
| made-splitit-long.2 | 990d0a8c0ed5285cfb3eddb5f5268e5cd8d3c3313ee50c9867e5fca442a8d979 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.2 |
| made-splitit-long.3 | b31c5b1c224384d04b46dddf09005b9367b4c8c0cb4accbb4022702ef09559f7 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.3 |
| made-splitit-long.4 | ccce4d1b51aeb6e16cdab788b3c18c4696d8df7dd616814e4a58f166dbe9e925 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.4 |
| made-splitit-long.5 | 713eaa980f4abe83adb9e5662dbf18a15c6d3013d441fc6d90befaf294a2fc43 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.5 |
| made-splitit-long.6 | b92cbb095d5fbcca0a399099633892f3cf876f1a47527ebd4835c0b88a94ef81 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.6 |
| made-splitit-long.7 | 91a7cb12c9be83c922ead1f08ea949e4795cc0dab9f63db85571910f014bdddb | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.7 |
| made-splitit-long.8 | f581be8b358f32731b9a4479d5a897e183da65ae86c4315104b193a7cde76297 | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.8 |
| made-splitit-long.9 | 985250e22190922ca28b28d39c4d0d40d6adfcba3638c9e0b35dd7879f9dc1eb | 2100 | derived:cache:specimens/splitters/fixtures/made-splitit-long.9 |
| made-splitsville-data@1 | 508735d829ab7f4f497b259bad9070552bcb1af53241a0f902f19cb55e83db97 | 29166 | derived:cache:specimens/splitsville/fixtures/made-splitsville-data@1 |
| made-splitsville-data@2 | 04990424d8530a90ec361d20d5731ec08f17e5576d15f3a70391386303f170bf | 64000 | derived:cache:specimens/splitsville/fixtures/made-splitsville-data@2 |
| made-splitsville-data@3 | 0308455655112e61482055054f0a482e2564e60cd3462f1048e9e5843ac93ecc | 128 | derived:cache:specimens/splitsville/fixtures/made-splitsville-data@3 |
| made-splitsville-long@1 | 4b9084c726d5e0690fec0ec4a698e09190440c9394b57062730fe263908e437d | 29166 | derived:cache:specimens/splitsville/fixtures/made-splitsville-long@1 |
| made-splitsville-long@2 | 57a19e0a84190c6f9af06df9bf464e1d69cb46117d2c6f98b64d76d006c5919a | 64000 | derived:cache:specimens/splitsville/fixtures/made-splitsville-long@2 |
| made-splitsville-long@3 | bcbf3dcfd7ab80521e03b375c24687974cd1946ef5b83c7619d0e9bbb752b48f | 76 | derived:cache:specimens/splitsville/fixtures/made-splitsville-long@3 |
| made-splitsville-plain@1 | 193a28eedc6378d07ef12256ce39cf28ab43c037f2771a026a10e43d0993c8f7 | 64000 | derived:cache:specimens/splitsville/fixtures/made-splitsville-plain@1 |
| made-splitsville-plain@2 | 6eb85975c6029751a3691e56d6909d253bd67a500523a6606eba01a97e3d9d57 | 64000 | derived:cache:specimens/splitsville/fixtures/made-splitsville-plain@2 |
| made-splitsville-plain@3 | e99ce4975562cf5d837b87d3e5e525a6181dd8931168bc7d4426659cff1f4673 | 12232 | derived:cache:specimens/splitsville/fixtures/made-splitsville-plain@3 |
| made-splitsville-small@1 | 7646f1733bae9f8ec862375042735a8dbaed8258e534ca885088c3e31b565269 | 29166 | derived:cache:specimens/splitsville/fixtures/made-splitsville-small@1 |
| made-splitsville-small@2 | c5f442f5582ff0b36c60b41368f619cd9ed357160e148e349ce2a75c489045e4 | 202 | derived:cache:specimens/splitsville/fixtures/made-splitsville-small@2 |
| made-nulib2-bzip2.shk | 559c2ebaf3db5e1cd95d018da01559c8aa72931a5ffe56402da423c6cf922f36 | 30465 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-bzip2.shk |
| made-nulib2-deflate.shk | 11c244344373dc08b59078fe6a7c57ca19d34c5783446e291d5cc2d8bd5a4707 | 26795 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-deflate.shk |
| made-nulib2-lzc12.shk | fe3a92d1965c642ce0b773758683016fd21462c923905efd97bfb94918bd155f | 46623 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-lzc12.shk |
| made-nulib2-lzc16.shk | 6e67ce7fdaccc71062fd089cb5dc2db5ff96ad2755ff52f5cd3ef84e6d200b5e | 43861 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-lzc16.shk |
| made-nulib2-lzw1.shk | 26937b98bf3f35a67c96a0e2fab2729b9b3c82f89880d8a62b6a238595092625 | 43596 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-lzw1.shk |
| made-nulib2-sq.shk | 819b9290ca76b7b40c166ca13004c63f62e37f737366f5790b267e73e2c8ea2e | 60306 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-sq.shk |
| made-nulib2-stored.shk | ae97162244b723797bdef30ce1e718e21a2983e20c9486103234670d0a83e57b | 84365 | derived:cache:specimens/shrinkit/fixtures/made-nulib2-stored.shk |
| made-nulib2.shk | 696965b566c1611b75e3addc29c47bf3ccad16b657df2cdbccd5ae5bf824d24d | 41532 | derived:cache:specimens/shrinkit/fixtures/made-nulib2.shk |
| mankato-halfwit.hqx | 884ef2677be0c7eb4feab70777536b7022bc9084ddf46cb0580ad586e45bea96 | 104063 | http://www.nic.funet.fi/index/info-mac/font/mankato-halfwit.hqx |
| maz143.sea | 578265d5e965b48277f940cff989b88ac4a44047d486201519277d2104e03ed4 | 60800 | http://www.nic.funet.fi/pub/mac/init/maz143.sea |
| mcsink70da.sit | 07cd55cfb6025c1a7ca465a3e55e41223179bad167a69c6e18f1cbf1bc5070cb | 73984 | http://www.nic.funet.fi/pub/mac/da/mcsink70da.sit |
| mcsink70files.sit | d34d82babe93f33b08910640b46161d4100181f8ff818e90fb052cece832de97 | 45056 | http://www.nic.funet.fi/pub/mac/da/mcsink70files.sit |
| memoirda11.sit | e6e58ffeff90d1c624facb86c9d71b4bbd486b6fda479b08fdf2af1724d0eb55 | 5888 | http://www.nic.funet.fi/pub/mac/da/memoirda11.sit |
| memorymanager.cpt | 088d8bce4df2cb3dfa60fe9bd0c3311bf3fa127bd077fcd0b26dc1fce48c056a | 14208 | http://www.nic.funet.fi/pub/mac/init/memorymanager.cpt |
| menuselect25.bin | 2cf99b870a1e3f2ebabec23969db3dafc82818022dac8cd8b084f47f9a5c76da | 1847 | http://www.nic.funet.fi/pub/mac/fkey/menuselect25.bin |
| messages12.sit | 8cc74d59b38a0d122f7a2dd66661374f691efeb70a815fd75423e55ce8506669 | 26063 | http://www.nic.funet.fi/pub/mac/da/messages12.sit |
| mews141.sit | 56f3bd92deb2b86284ffd206b824d9ee291616adf7f0a99f98de84f758a20eb5 | 270359 | http://www.nic.funet.fi/pub/mac/comm/mews141.sit |
| miniscreen12.sit | 9a64720529da2e759db8adbdfe95d56a220589918d2468e75544dcf51ac4dd85 | 5268 | http://www.nic.funet.fi/pub/mac/init/miniscreen12.sit |
| minorrepairs101.bin | a9364be4eed36a2058693572afc21488c839d064596d4c9fe4536d71f41a3e0b | 6400 | http://www.nic.funet.fi/pub/mac/diskutil/minorrepairs101.bin |
| moire322.cpt | 9a165388e90e306ce957fc4f2e93dc1ac7ecc95ddd6e13b3f4e8dbf087819374 | 64256 | http://www.nic.funet.fi/pub/mac/cdev/moire322.cpt |
| mombasa.sit | 18f162982795d99db703a3461d2d8819b1fcadeaa1bd787b38e850d3aef7a549 | 94094 | http://www.nic.funet.fi/pub/mac/games/mombasa.sit |
| moo-moo-encode-17.hqx | 95ed7c7b7f4c9d6427056f2421b6f4638854a2bf9aa286f22178d76cfc6a8bfe | 128396 | http://www.nic.funet.fi/index/info-mac/cmp/moo-moo-encode-17.hqx |
| mountimage12b2.cpt | 0d17315471922400555ae29d203854ea74c0b87fcd97a9daa9d5d0d83b15f545 | 6912 | http://www.nic.funet.fi/pub/mac/diskutil/mountimage12b2.cpt |
| multistation320.sit | 3d1d302dd2b27151e7c03574890664ad406d9ca007be2df734f1b3f03386aacd | 100899 | http://www.nic.funet.fi/pub/mac/comm/multistation320.sit |
| music-file-formats-10.hqx | 4ac412a3d65982a6e8bc1ffb9ca11c67b50781c9fd00667da1ecc04e73d58652 | 234735 | http://www.nic.funet.fi/index/info-mac/info/music-file-formats-10.hqx |
| mwrt17.sea | 6f2708eadd610b97d63bb252ea9dbd986bc291d29c67825ac05eb26370653200 | 75904 | http://www.nic.funet.fi/pub/mac/da/mwrt17.sea |
| mystic_8-ball.sit.bin | 0c5ee245fdfae554c4fe0ef17f2892c3ac36201d180986d5d1df7688ea06bc35 | 219520 | http://www.nic.funet.fi/pub/mac/appl/mystic_8-ball.sit.bin |
| naff.hqx | ffc3a8055c0be9f428cff12b5efecc8c9b05b794fca48dc660c58b92c70aabf7 | 12839 | http://www.nic.funet.fi/index/info-mac/cmp/naff.hqx |
| nekoda.sit | 3261b87f478ee0a3a0155a961b94c839d349bdde1e3ad706b838a32e1f202787 | 12916 | http://www.nic.funet.fi/pub/mac/da/nekoda.sit |
| nettron21.cpt | b4ce5d0e4fb9fd7bfc80a0e555bcee81401538b3830a4103dd1a9d5e65bd96cb | 100480 | http://www.nic.funet.fi/pub/mac/games/nettron21.cpt |
| networktime101.sit | 4251506da6f525145e9e1640c39dca9809e0509604cbcd9d400677fdc2c6b42a | 88320 | http://www.nic.funet.fi/pub/mac/cdev/networktime101.sit |
| newer111.cpt | 9ca255dc5f109bb30d10052ca59eaa6c2a28a31ec5b7df33b395707c9b7b8f17 | 69632 | http://www.nic.funet.fi/pub/mac/diskutil/newer111.cpt |
| newpython.sit | 2e53e6372ed599090c5ffcd6dcbfa0507c5a1dfb68cb100053f4ac73b8e652b6 | 80256 | http://www.nic.funet.fi/pub/mac/sound/newpython.sit |
| nifty-drag-14.hqx | 32b37af8f07701eae087ef97240ce840e5610f95c1b5c4d67e8bb26f0f7e93b5 | 86841 | http://www.nic.funet.fi/index/info-mac/gui/nifty-drag-14.hqx |
| nilminder.bin | 79290e946e78d0ba9b834156331d474e7052bb5539b684bc2d4f8640d9fc8166 | 19829 | http://www.nic.funet.fi/pub/mac/da/nilminder.bin |
| noble-ape-0659-src.hqx | 13add3c00d58ab903a15cb9be01355677a0ef626a855e06d4d46560a4c398611 | 260965 | http://www.nic.funet.fi/index/info-mac/sci/noble-ape-0659-src.hqx |
| now-compress-expander-101.hqx | be1596a1ff6d0ffc3b1074264223da4fc89b8397710e4113760eea4c9a8df206 | 120498 | http://www.nic.funet.fi/index/info-mac/cmp/now-compress-expander-101.hqx |
| numbercrunch.sit | 272a823d3156a70bed11719f0bb40c6324c5fcf1c63f955d8f92b662b4fb63c4 | 65915 | http://www.nic.funet.fi/pub/mac/da/numbercrunch.sit |
| nuntius11a2.sea | cf477703cf19d96297dabe9db1c1edb1a6a55d614a5db21c606b64ce3ee0bdf7 | 270720 | http://www.nic.funet.fi/pub/mac/comm/nuntius11a2.sea |
| nuntius11a2src.sea | c7bf90d15a191dc171aa13d53c5c61a0c59170bb45655acfe6380340f229d867 | 267776 | http://www.nic.funet.fi/pub/mac/comm/nuntius11a2src.sea |
| orbit-3d-10.hqx | 79b2752d548915017bbd3267e3ad170699e1e49bfcabf9fff9b27d077e80eaee | 238681 | http://www.nic.funet.fi/index/info-mac/sci/orbit-3d-10.hqx |
| orbmazez.cpt | 2c32237f255f408cb91201aafccb1a4e8ae65322def14f6d02f64b583df5d231 | 203136 | http://www.nic.funet.fi/pub/mac/games/orbmazez.cpt |
| otc-fm-68k-glue.hqx | e22609669b5cc331f70e88bad4f367d3a55575f5715fae542f84115f6cf75b79 | 287052 | http://www.nic.funet.fi/index/info-mac/dev/otc-fm-68k-glue.hqx |
| packit.pit_.bin | 34ca0afcc6feae8e7aae7df4a948e6544d1f0958c2b930bd3edcb1cd0187fbe4 | 62080 | https://old.mac.gdn/apps/packit.pit_.bin |
| packit13.bin | 65da4e1d658e82f3f9cdfec79c37607a1cb7bb69ddc5044fcf5a30a9be603691 | 29952 | http://www.nic.funet.fi/pub/mac/arcers/packit13.bin |
| password.sit | a69d533976d266deb624799cdef1353ffdf139b872f597856516e1261935e1ab | 7632 | http://www.nic.funet.fi/pub/mac/appl/password.sit |
| pc-errors-and-help-11-hc.hqx | abf5e77a7aa148269db620412eaa5af5d966538812884f504620ceb85667780b | 82841 | http://www.nic.funet.fi/index/info-mac/info/pc-errors-and-help-11-hc.hqx |
| pcal296.cpt | 9f86562400850599ed15f26b43689f57db24abafba644b1526db03c4df3c03a5 | 42595 | http://www.nic.funet.fi/pub/mac/util/pcal296.cpt |
| people-lister-11-sv.hqx | b401ed3f9a6fe51b22a9f5f3f2a56f45051cb13876c5fa81d1f685a6f7a3dbe8 | 221688 | http://www.nic.funet.fi/index/info-mac/app/people-lister-11-sv.hqx |
| phonebook-plus-373.hqx | ac1ebe1abd6d11302a3e7b52faeac233cb3fbf8051813806e3dead220090920a | 301334 | http://www.nic.funet.fi/index/info-mac/comm/phonebook-plus-373.hqx |
| picmeup.sit | e145a4d77af73ab7b257ec59a9045bf0baaa1a443884d147ac527161c98c51e6 | 44800 | http://www.nic.funet.fi/pub/mac/appl/picmeup.sit |
| pict-to-pict.hqx | dbc47ca731fd0193fd90b8c31060298d035c71e01e1cbae03c2afb510807d89b | 10511 | http://www.nic.funet.fi/index/info-mac/cmp/pict-to-pict.hqx |
| pkgtranslator.sit | db42f459776c3bc5de3f9228da482cf7c9377788705fcbcc75a9cc17cc29348a | 40064 | http://www.nic.funet.fi/pub/mac/arcers/pkgtranslator.sit |
| pkz101.exe | f36d9551c1917a7990db2b4582191656d748179ea2bd15499294388e9c4fa458 | 131517 | https://discmaster.textfiles.com/file/32597/Disc.iso/ansi/x3t9/area02/pkz101.exe |
| playground.sea | ae9fef554876285d951ca19f358eb23580af74b64ae074572dbb34abf1574969 | 85760 | http://www.nic.funet.fi/pub/mac/games/playground.sea |
| pmailmac.sea | 2698c114dc096fa90e80f831f9a48154fc2aeff789044adefd4d537eb45f35c0 | 138135 | http://www.nic.funet.fi/pub/mac/comm/pmailmac.sea |
| pointingdevice.sit | f14ebedf90b40b3a0154393cacc9835bf778307225fde12c6cb5377459115a87 | 7680 | http://www.nic.funet.fi/pub/mac/cdev/pointingdevice.sit |
| poly2.sit | 692f686d3549021f221634fd59193dc509d350a09d6c3cad63ad4c942799731c | 143488 | http://www.nic.funet.fi/pub/mac/games/poly2.sit |
| polyglot.hqx | ad37186562a2bec7ac502603ea5c4c4e1154513a31c3670d6e4883310c2e4a3c | 110400 | http://www.nic.funet.fi/index/info-mac/dev/polyglot.hqx |
| popchar110.cpt | d880df7c2617b181005a7bbdfd44a7305c44def6edfbf3b2de875da86ac83252 | 26880 | http://www.nic.funet.fi/pub/mac/cdev/popchar110.cpt |
| popper-1.7.tar.Z | 8a914d24bfdcf507ec1dc8c2f4ad58ad8f8a25a075792aaaba3b3997d1b9b349 | 59323 | http://www.nic.funet.fi/pub/mac/comm/popper-1.7.tar.Z |
| power-cm-10-jp.hqx | 0c8caae3af78cf3b24d9ec6acd2c679b1b67310998659d17cf25bbc32fdf9ac6 | 15764 | http://www.nic.funet.fi/index/info-mac/gui/power-cm-10-jp.hqx |
| ppc-mac-prices.hqx | 37bf4bd6114fe1ab590b23c58c6e53c74f5c041919f05a895b146be81e7f0eb3 | 8304 | http://www.nic.funet.fi/index/info-mac/info/ppc-mac-prices.hqx |
| ppc-press-releases-94-03-14.hqx | 2bc0fc2edf3bcef364cccc59e24616ae3295ab9fd68d4cc3e54c25e508f13d8b | 22024 | http://www.nic.funet.fi/index/info-mac/info/ppc-press-releases-94-03-14.hqx |
| privacy-encryption.hqx | 05c7056cdabcb617b5f6f7a6d378391ac047e3813abb03108fad2ea207a5f2dd | 65791 | http://www.nic.funet.fi/index/info-mac/cmp/privacy-encryption.hqx |
| privacy-for-pals-15.hqx | 77dcbd764c53b862860f0ffbc6c4e173395d8f1dc06673d2c4c909a834596319 | 89557 | http://www.nic.funet.fi/index/info-mac/cmp/privacy-for-pals-15.hqx |
| psiwp16.bin | 3d6153193f52a70b6754a96c5e46f8ac28144c1cf2faa85072d248e0fb7dbfdd | 72064 | http://www.nic.funet.fi/pub/mac/comm/psiwp16.bin |
| publicfolder101.bin | 15a91dfda48e659a3c8ac7b65e707f0bc4ea01d8c457ca735dd295e33396fdb7 | 41984 | http://www.nic.funet.fi/pub/mac/comm/publicfolder101.bin |
| pup-decryptor-20.hqx | 221de4fd12bdca2010566278fde6853f83c70eb5d6d370a5ef8e703afcc8fbb7 | 16132 | http://www.nic.funet.fi/index/info-mac/cmp/pup-decryptor-20.hqx |
| puzzle-getter-08.hqx | a18770ab565c92d726136c81ee0d8f51182d909e795d125cacd4f9a8ff92b549 | 125395 | http://www.nic.funet.fi/index/info-mac/game/puzzle-getter-08.hqx |
| quick-converter-15.hqx | 33915201dcf2cd400a9cda3d3b33693c2a8f6e0e2c95ad80788b2376a4ecdb45 | 45679 | http://www.nic.funet.fi/index/info-mac/cmp/quick-converter-15.hqx |
| quickview.sit | 4d20cb92647a046d47d36c2603789949a44ef4d6ac8bdfc0c280081a9b0ce2f8 | 13363 | http://www.nic.funet.fi/pub/mac/da/quickview.sit |
| quill120.sit | 3262dcd768adce76c38e4b2ecaed9a56427d50eee19e5f83aaa7c910f76da6b9 | 16384 | http://www.nic.funet.fi/pub/mac/da/quill120.sit |
| quo-edit-mini-11.hqx | a37d60e6876b8e6a2e3ccd1e83666040b96dd5cf487a80bbea65c60df084da11 | 55743 | http://www.nic.funet.fi/index/info-mac/text/quo-edit-mini-11.hqx |
| quovadis.cpt | 923517ec79aef4e9fffa6461e3920942ab8ef93aa41a2e910e8add6c57a5b069 | 56704 | http://www.nic.funet.fi/pub/mac/games/quovadis.cpt |
| rasterizer-12.hqx | 9c91cd0d77b34057989752cf586f79f616e0bf5e45b0d8bd8f6fff05b642904c | 42901 | http://www.nic.funet.fi/index/info-mac/game/rasterizer-12.hqx |
| realdrag.bin | eea72f7b0fe7e5bddc78531b9fe15ee837ee59ae574b6e6c746b4370f4ee139e | 6656 | http://www.nic.funet.fi/pub/mac/init/realdrag.bin |
| recipe10.cpt | 423f4e0ec1931f96c7feb990c2c1564cbd0496d54e6a1a3fd08fdb93a4d87365 | 104832 | http://www.nic.funet.fi/pub/mac/appl/recipe10.cpt |
| redryder92.bin | faf770e41283c5c8dd5e68ef69424524e33585c460b467decc4ce45d05cacdd3 | 178320 | http://www.nic.funet.fi/pub/mac/comm/redryder92.bin |
| remember212.sea | 5d3c83c5e4f271b5adf63e9c39285864874ce4d001d06ab10448c586089f4a38 | 164736 | http://www.nic.funet.fi/pub/mac/da/remember212.sea |
| resfork-killer-20.hqx | 8748948c11d4e4a6a79ffd534e6821120edf0b5816d24fbc81bd93feb9567d7e | 53736 | http://www.nic.funet.fi/index/info-mac/disk/resfork-killer-20.hqx |
| reshandler21.sit | 0753594ba3b2560f3269c929bd982a22ed975cf2f0124f5e7bab645785b4ae5d | 7867 | http://www.nic.funet.fi/pub/mac/fkey/reshandler21.sit |
| resmaster.sit | eecfa4a0bec1aaa9914629a8bebfe4175dda500abf8d3399e74d7b841f233c38 | 24148 | http://www.nic.funet.fi/pub/mac/da/resmaster.sit |
| retrospect-2i-patch.hqx | 821fb33a816f112765f44a5924c760831ed0facd457a8d8ed41589102dd6a445 | 39354 | http://www.nic.funet.fi/index/info-mac/disk/retrospect-2i-patch.hqx |
| reversescreen.bin | 3ff8c666221f707d4262a4542f9082a535ba693ae28bfdc30c6c5fbc0a495f44 | 1944 | http://www.nic.funet.fi/pub/mac/cdev/reversescreen.bin |
| rexnebular_1_0_0.zip | 413ed07cba844da89d87d8e12ef18307aae11980a7d1c5a56d9c72e0af50cfb0 | 31167318 | https://old.mac.gdn/games/rexnebular_1_0_0.zip |
| ripem-mac-08b2.hqx | 993fb34741a166ac9bfb14d8bbf4af98f28c80c44c86d862128772768111cb36 | 186185 | http://www.nic.funet.fi/index/info-mac/cmp/ripem-mac-08b2.hqx |
| robert_s-text-cleanup-10.hqx | 2b2960ec1d9bc617d5526bdad2911ac4cbc08a77cb8b676d602ed74fef576eae | 73817 | http://www.nic.funet.fi/index/info-mac/text/robert's-text-cleanup-10.hqx |
| rp-converter-11-hc.hqx | 7e31e419eb54d90a0437734b81a9a65a406857ea8d19d3893cd5cf05c9df34c1 | 10834 | http://www.nic.funet.fi/index/info-mac/cmp/rp-converter-11-hc.hqx |
| rtf-to-tex-101.hqx | bf70e4e38d042384d3da09737a6722fefd52b41e96fc52c3c06cb58f2c1e5b8c | 138100 | http://www.nic.funet.fi/index/info-mac/cmp/rtf-to-tex-101.hqx |
| rwasm-202.hqx | 7550c2a0d9c0e592d8c9eb012bf6b1e6af1a82a8cd1bc2ddde6985ab40d71572 | 89399 | http://www.nic.funet.fi/index/info-mac/dev/rwasm-202.hqx |
| sabine-doscbthm.hqx | 5d5f39175e6dd3d80e654de3fb32c2c77324eff95254fd9f5363aaac12ef0fc1 | 20853 | http://www.nic.funet.fi/index/info-mac/font/sabine-doscbthm.hqx |
| scope.sit | f1823c1372d5f7c38059236e026f54702ca4c6cd10e2a2af976662c70fe40832 | 23035 | http://www.nic.funet.fi/pub/mac/da/scope.sit |
| script-palette.hqx | d33ecb505186de18a3789cd55626f9e9ccd1a32262b4292177cc178c7cbd153d | 92955 | http://www.nic.funet.fi/index/info-mac/dev/script-palette.hqx |
| scrollbarpattern.sit | 97c904616883f449d785b70570ab165ee43f2f8f4e74a3ed52427955d208cae7 | 3829 | http://www.nic.funet.fi/pub/mac/appl/scrollbarpattern.sit |
| scsiodometer12.cpt | edc3cad7ee4ffda8a57d37d785b1a8a5fc044a2558644bfba7409ca7b90cb90c | 10496 | http://www.nic.funet.fi/pub/mac/diskutil/scsiodometer12.cpt |
| seasons-greetings.hqx | 1ec6b2cf4b081f46ef81905ac21ecdba71c062a9e2845a767eae8b69f3edcbf3 | 106441 | http://www.nic.funet.fi/index/info-mac/font/seasons-greetings.hqx |
| set-aux-binary.hqx | 9f5d95802581f5d2b1aca0e90b2d96bcb51b8c08691fa759a47e2a7b18e43362 | 6517 | http://www.nic.funet.fi/index/info-mac/cmp/set-aux-binary.hqx |
| setvolume.sit | 6bf604d98e42a794b7204ccf364aadba81bf903998407c4efcab43e8c2c39dd9 | 3669 | http://www.nic.funet.fi/pub/mac/da/setvolume.sit |
| reduce-wild-2048acad.zip | a2f82f777fd9f6396f6af8d0850f9de4cc6c21e81d065f6ef065854296097551 | 1893 | https://discmaster.textfiles.com/file/22874/PC%20Action%20Issue%2070%20%28Settembre%201998%29.iso/pca/drivers/number9/revolu~2/2048acad.zip |
| reduce-wild-america.zip | 3950d03046184339c99c306f36bfbfc88b5f80b272023cd6bcd08bf1321402cf | 25962 | https://discmaster.textfiles.com/file/13207/Graphics%20Pro%20Shop.iso/tools_8/america.zip |
| reduce-wild-checksum.zip | 171aa3bf61be870b785fa1fb91c639f1c1f1c25b31a5dc88a077469782117ef4 | 17920 | https://discmaster.textfiles.com/file/14335/MEGA_ROM_1.cdr/hacktext/checksum.zip |
| reduce-wild-fractlan.zip | c1da3d7da214e987d263156b08458f87b72eb3bd5f99609b8cca27cf07499415 | 1805 | https://discmaster.textfiles.com/file/1971/RBBS_vol1_no2.iso/008p/fractlan.zip |
| shrink-wild-BBA.zip | 5db866de2f251c8c62761fcd2a279444ddac20e4a06c1f6a48d71dbbcb6cd6c4 | 1273 | https://discmaster.textfiles.com/file/11844/support.isiresearchsoft.com.zip/support.isiresearchsoft.com/pub/mac/user_contributions/styles/biology/BBA1.uu/BBA.zip |
| shrink-wild-dream.zip | 72c8d96599ab16675bb9ca122092fc4119f57adc76e0f48939ccf22e99437542 | 90101 | https://discmaster.textfiles.com/file/10601/Phoenix_CD.cdr/18a/dream.zip |
| shrink-wild-titanic.zip | 36da01a0137fa5bf71b38c4becfb0ee45db1ad980c460dccfbeda9395ddd6ad9 | 172972 | https://discmaster.textfiles.com/file/10564/Giga%20Games.iso/msdos/adventur/titanic.zip |
| shrinkit34.sdk | f3abf41570fc25aed109041b43f9615a7291c961b8e1608bdd93d487fd5d4b2e | 108386 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/disk_utils/archivers/shrinkit34.sdk |
| sierpinski-triangeln-1-swe.hqx | 37d7e6398f4c842c366be18788c4a590672d94bd57781b6c383c53afaf449d58 | 10240 | http://www.nic.funet.fi/index/info-mac/sci/sierpinski-triangeln-1-swe.hqx |
| sigmaedit.sit | dca7b8eef3b3a3f30109c964517dc86d89d8776b5f3fe86260fce9dad2b5b745 | 50780 | http://www.nic.funet.fi/pub/mac/da/sigmaedit.sit |
| signaleditor121.sit | b039ddd55577c453a02d5b2b34d43cb2fffd41690b92255d73758f3d7d5fe397 | 113652 | http://www.nic.funet.fi/pub/mac/sound/signaleditor121.sit |
| simsonite11.cpt | f7c70caacb2f25969a258196be384ca86abebd18e50a8df48639ce308430c6d7 | 4608 | http://www.nic.funet.fi/pub/mac/util/simsonite11.cpt |
| simulator020_01e.sit | deb6bfd64c5d30c89a907be9b6266f425b1ff84fba1ab7d9da05d99f6792dff5 | 13568 | http://www.nic.funet.fi/pub/mac/cdev/simulator020_01e.sit |
| sit-cpt-110.hqx | 5eef9f2bdf2937b9fbbed1a325947e05255cca2306df557919762a6edfcd8bb1 | 25386 | http://www.nic.funet.fi/index/info-mac/cmp/sit-cpt-110.hqx |
| sit-expand-101.hqx | 3ae880040749aad89478a26b6cec7ae76f7b7bad614fbb1e7f08b36da4b3c8f4 | 32074 | http://www.nic.funet.fi/index/info-mac/cmp/sit-expand-101.hqx |
| sitcrypt-wild-F7Menus.sit.bin | 8c7b967380756013b63bcd5c32e19018ec0596c89abf4069e07d5bc0d0956717 | 5120 | https://discmaster.textfiles.com/file/14749/info-mac-1992.iso/Utilities%20(util)/Finder%207%20Menus!/Commercial%20Finder%207%20Menus!.sit |
| sitdoc.sit | 14e15401c17957f1eac742134cf9c794e6a3d4a73daded2c9311e2ce62dc37ee | 34026 | http://www.nic.funet.fi/pub/mac/arcers/sitdoc.sit |
| sitexpand101.sea | 26ddd9a5390446bebcb2f11196a38e7a1ecd7222a7e6e0d19bbef960f263575c | 23296 | http://www.nic.funet.fi/pub/mac/arcers/sitexpand101.sea |
| sitopt-wild-DNAnalyze.sit | f45524d9ea18ff5fdb69ae38bf10476053ef0807c6dbd3870d0ec39df66566c9 | 186218 | https://discmaster.textfiles.com/file/21174/Eagles_Nest_Mac_Collection_Disc_5.TOAST/Science%20%26%20Religion/DNAnalyze/DNAnalyze |
| sitopt-wild-Phantom.sit | 213d0d735d661c8cf23a57cb5f594ded966074c5a1148bdcc234428eb6c1fef7 | 233900 | https://discmaster.textfiles.com/file/21174/Eagles_Nest_Mac_Collection_Disc_5.TOAST/Sound%20%26%20MODs/Phantom/Phantom |
| sitopt-wild-QK21icons.sea.bin | 30a84ccecabc638c32bf7cdfd0327fcba93e27e5d21cb0ef925c6ba1cfd595de | 29696 | https://discmaster.textfiles.com/file/13263/Giga-ROM%202.0.img.Bin/System%207%20SW%20%26%20PD/UTIL/System%207%20ICONS/QK%202.1%20icon%20family.sit |
| sitopt-wild-SoundEditicons.sea.bin | f482df2a1385c4b631b678b8ff7bf95ab3bdb4072f96bb8438e6a6eced4f1b34 | 27264 | https://discmaster.textfiles.com/file/13263/Giga-ROM%202.0.img.Bin/System%207%20SW%20%26%20PD/UTIL/System%207%20ICONS/SoundEdit%20icon%20family.sit |
| sitrep2.sit | f2e95a57f590d1d5f6a2fc65bda8c295b2277c6418743c08ac2cbb3fb97c4ad0 | 48256 | http://www.nic.funet.fi/pub/mac/arcers/sitrep2.sit |
| sittocpt110.cpt | acc8214b4bcdf5b21818e300b4a15f1ec3978267d016d586ef0d153f2c3d19bc | 18560 | http://www.nic.funet.fi/pub/mac/arcers/sittocpt110.cpt |
| sliptelnet.bin | cc616579c55a39b39ea379a3fcb064e47f64de737f69d42c0f87ef2104c3ce8b | 284638 | http://www.nic.funet.fi/pub/mac/comm/sliptelnet.bin |
| smart-saver-34.hqx | 51cdd0bf7b361a1a2ad518c314641ca72e4cd4a04b2898f45207595b4e7321ed | 139762 | http://www.nic.funet.fi/index/info-mac/disk/smart-saver-34.hqx |
| smartkeys2.sea | b0173040cb29c5a823672a4ec47b324dec08ece7f96b4fd6c4b38899a962e3cd | 40064 | http://www.nic.funet.fi/pub/mac/cdev/smartkeys2.sea |
| sndpatch2.sit | cc8c3b7ea94c658a0f23727d68f79df44222c6850f450e4805acef8a0f9890e9 | 64511 | http://www.nic.funet.fi/pub/mac/sound/sndpatch2.sit |
| sniffles-20.hqx | 2291f52199aa9c888a5c5934dd709cbb4243ae5bfec43605e74c452b3aeefcab | 113572 | http://www.nic.funet.fi/index/info-mac/comm/sniffles-20.hqx |
| snow.sit | f6828e9cdc4df90bd8969f13d1718fc3443e98f8075c2c8b73f2f9ef3c9be8c1 | 7296 | http://www.nic.funet.fi/pub/mac/da/snow.sit |
| social-styles-assessment.hqx | 7d76c5d6ad3f10b7698c46e63a78cf2380a60365cc3275fd86b6a104e55f7119 | 107806 | http://www.nic.funet.fi/index/info-mac/app/social-styles-assessment.hqx |
| somesounds.cpt | 01f9ec8eec59bea94aaaab7a83862922e4675ea3dc6d6f8d02b33708c85aa2ba | 109440 | http://www.nic.funet.fi/pub/mac/sound/somesounds.cpt |
| soundextractor10.cpt | 07f4b4b87302654f9ac425ff80c1bc7dfc057f85b0e5b589f16c935e77aadcaf | 13952 | http://www.nic.funet.fi/pub/mac/sound/soundextractor10.cpt |
| soundmover17.cpt | bc257adf48cf7c98cd4485dd74c3efd81b316ac53a9debda6e2c3f612ad40887 | 90112 | http://www.nic.funet.fi/pub/mac/sound/soundmover17.cpt |
| soundscrapda.sea | 906253d62c4282958cd5a9e0a1e33ca7367807e6aa535edd5ed819c6d7288c8f | 28544 | http://www.nic.funet.fi/pub/mac/sound/soundscrapda.sea |
| space-saver-update-501.hqx | 0749e612336bda1591667bd27a8ca9c7f9c39b5bf105071a0b76fe8d13fa2532 | 184587 | http://www.nic.funet.fi/index/info-mac/cmp/space-saver-update-501.hqx |
| spconfig_reset.bin | 9069491795ee6412ac3a4e323595afb2ef9c4599935c3856e5128abd1d4e80c8 | 2061 | http://www.nic.funet.fi/pub/mac/appl/spconfig_reset.bin |
| spectregcr30keymap.cpt | f1df64e4dff5e1ec91be95cf78ec02c70e61adfa69a78791a992e04be04de2e3 | 6400 | http://www.nic.funet.fi/pub/mac/da/spectregcr30keymap.cpt |
| speedbeep.sea | 1acf2056d0977bad4b3f98e8b95fcb1eec05509c2cbc9e7f31d43bb153c78f28 | 52480 | http://www.nic.funet.fi/pub/mac/sound/speedbeep.sea |
| splits-ville-101.hqx | db365c6512d697778713673c561e4664aa3499b78440c6d6c1554d77fa87fd1c | 222894 | http://www.nic.funet.fi/index/info-mac/disk/splits-ville-101.hqx |
| spoydworks121.cpt | 7f17a7c8e85e8b48c4c054b7765f04fdb67915e93340e612fd26712bb9d1bd77 | 56448 | http://www.nic.funet.fi/pub/mac/games/spoydworks121.cpt |
| ssavefkey.sit | f3332b1395d6a97591456dcf4607ded8e07722049e5dbaa8f9a0a6cdcb5ed433 | 3712 | http://www.nic.funet.fi/pub/mac/fkey/ssavefkey.sit |
| star-gate-132.hqx | f2d5866cff05861f1bdc7ba24afd6b0eb7eec3fbc187d4024b0ed2207450bbf5 | 244944 | http://www.nic.funet.fi/index/info-mac/comm/star-gate-132.hqx |
| stego-10a2.hqx | 48148ad84064299a79915b94b0a48cfd74228a1b6a742a760cd793abbb55af6c | 267178 | http://www.nic.funet.fi/index/info-mac/cmp/stego-10a2.hqx |
| stopwatch11.cpt | f9640d22eae055508aef447d49a80da3bebdef490b72114b7d9405fa14842b26 | 12416 | http://www.nic.funet.fi/pub/mac/util/stopwatch11.cpt |
| stuff-and-hex-10.hqx | ab42148a10ee6f67e1282fae6096843d6910d4390d4ebefc96de64396bc685f4 | 22927 | http://www.nic.funet.fi/index/info-mac/cmp/stuff-and-hex-10.hqx |
| stuff-stuff.hqx | 80dffc66888a3645846ccd5b2853da7346093dcb5a749dd193c90721308e7664 | 48239 | http://www.nic.funet.fi/index/info-mac/cmp/stuff-stuff.hqx |
| stuffIt-commands-osax-55.hqx | c43ca3a3087fcd17e7df4b888c343c8875527c9f8c575e22170d03d929030d92 | 91923 | http://www.nic.funet.fi/index/info-mac/cmp/stuffIt-commands-osax-55.hqx |
| stuffit-lite-scripts-as.hqx | 3e74b175519f261463f0fe691d24adebd5253c88442ccc9474e25bed4bd5fc2a | 28836 | http://www.nic.funet.fi/index/info-mac/cmp/stuffit-lite-scripts-as.hqx |
| stuffit151mstr.bin | 2a79f66987528aece87ba95f6b81e45b64c0e15b1f7694db164aa23252be4a3d | 493 | http://www.nic.funet.fi/pub/mac/arcers/stuffit151mstr.bin |
| suitcase-214-update.bin | c3d75d345aa9b3ff0065dd025d72842b0312a83befef865745131f9fc53f77d9 | 49920 | http://www.nic.funet.fi/pub/mac/appl/suitcase-214-update.bin |
| suitcase1210upd.cpt | 9d898a39239689c7e9ef768ca8b3cfb1db228fedd4a6d32e8dd4f20e60bb87ea | 33792 | http://www.nic.funet.fi/pub/mac/appl/suitcase1210upd.cpt |
| super-disk-utility.hqx | ee2806e14cd7faab4a82c01db40b4d2a46ea75b176e3acc48bb58ba0e3c321f3 | 27199 | http://www.nic.funet.fi/index/info-mac/cmp/super-disk-utility.hqx |
| superboomerangfixer.cpt | a2cfb0018c8d9760d090ab00abc1aaec8aa671d3c702db26a0a83e179069807f | 5248 | http://www.nic.funet.fi/pub/mac/appl/superboomerangfixer.cpt |
| swapmap.bin | 8961fd04be131f99e0483596613df4582d7c388d7139b6917a2fbb8a732c1966 | 1148 | http://www.nic.funet.fi/pub/mac/fkey/swapmap.bin |
| synth-arc-mixed.arc | db36b85b5f3a923adf2e6788414752d9112a9fa34ce2c4a03c7496ac6ff6ae78 | 9312 | synthetic:tools/synth_arc.py |
| synth-as-dosro.as | f37a48115da05e5919fc3a6e308350405cc195980aaefc81b0c37903cf96bdd1 | 261 | synthetic:tools/synth_as.py --case dosro |
| synth-as-meta.as | b740c8d7af4f6597f078e797db8be422f36c641bae47092d795ff6a880da7994 | 923 | synthetic:tools/synth_as.py --case meta |
| synth-dd-m3.dd | e08c20870cbe5dc089eb68ac302b40042e5ef186d0197162287ca77248b2ad9b | 941 | synthetic:tools/vmac/ddencode.py --emit m3 |
| synth-dd-m4.dd | 2572bade92c22502ed54a7e550ff95e3a4d092f076ed77a1cf434f268781e5bf | 1179 | synthetic:tools/vmac/ddencode.py --emit m4 |
| synth-dd-m5.dd | 1d0949a120fb108a732454278ca84247328ce53fdcb265278b24468dde6ac3fb | 600 | synthetic:tools/vmac/ddencode.py --emit m5 |
| synth-exo-Z.Z | f11f802daae22d9df385686b78cbd06026e1ff6ae0467ff7b6c803ee29204df5 | 488 | synthetic:tools/synth_exo.py --kind Z |
| synth-exo-gz-named.gz | 06cf163df204ed7bb5a8d70af55316def25bd4b171cacf268125cea36ab266ea | 99 | synthetic:tools/synth_exo.py --kind gz-named |
| synth-exo-gz.gz | 78773b077a911bfe6f73f2c83aab4062f9691d411f9b7a011a7be5bdab6d1498 | 81 | synthetic:tools/synth_exo.py --kind gz |
| synth-exo-tar-Z.tar.Z | ef13c8a0dc3d1ffb378c33d7acce5272547ea3d5875b4b8289a10a96eb5cb9f9 | 5476 | synthetic:tools/synth_exo.py --kind tar-Z |
| synth-exo-tar.tar | 5dc48193652cd26ca6920a3154e9a83c6f62ea13ca00df8bccda905e722b4abe | 20480 | synthetic:tools/synth_exo.py --kind tar |
| synth-exo-tarbz2.tar.bz2 | 029d60ff08ac10b17883c485efb3e3fdc8c6e41cce0e0159f914c76241f0209a | 3917 | synthetic:tools/synth_exo.py --kind tar-bz2 |
| synth-exo-zip-bzip2.zip | 067dc83fb82e03fd9074260f1df6bf4a27cf7d3e1258b780f799ba70883322e6 | 3852 | synthetic:tools/synth_exo.py --kind zip-bzip2 |
| synth-exo-zip-deflate.zip | 7764dab45911f96a647ad0f250393f4648fefb21eb311013028d39845398e219 | 3713 | synthetic:tools/synth_exo.py --kind zip-deflate |
| synth-exo-zip-deflate64.zip | 45d7a31c53a3577f4f758c39887e77681bcb2f6513b90321157921f246cac129 | 66080 | synthetic:tools/synth_exo.py --kind zip-deflate64 |
| synth-exo-zip-implode.zip | cf7fae26f4fc84a10ddda54e82000d1223a9987b792175d31e0134395d0adcf0 | 34799 | synthetic:tools/synth_implode.py |
| synth-exo-zip-reduce.zip | c6bbaed32158f95e211903c4f08428652aaab749627dfa45fed4158e622624c6 | 6516 | synthetic:tools/synth_reduce.py |
| synth-exo-zip-store.zip | 41013301e866c46e0c63b5915ac0098d9fbc045f64edaeaf6bf4ac37da16df04 | 8404 | synthetic:tools/synth_exo.py --kind zip-store |
| synth-macosx-edge.tar | eab9cacf41e73204e4d95fb22b4e92e217504d0819fe9efae093f935e3b307f0 | 10240 | synthetic:tools/synth_macosx.py --kind tar-edge |
| synth-macosx-edge.zip | 9a5e16448e1673d32396e7d7786d37b7f4039d54d7b44c0b913e9e3fa0227ab3 | 1126 | synthetic:tools/synth_macosx.py --kind zip-edge |
| synth-macosx-spot.tar | bebd7e1ba81daf12ebc2034007d849629bc3977d77f5c4ae438e02a0a3eb7987 | 51200 | synthetic:tools/synth_macosx.py --kind tar-spot |
| synth-macosx-spot.zip | 569a2ba1d857f427fb0ab2f41396f2cb3cc5b17d3d86d95f8cad98015c4306f1 | 7062 | synthetic:tools/synth_macosx.py --kind zip-spot |
| synth-macosx.tar | d8747c4907aff667847b9728e12afb9f8a430f26fe65e6e67c938e3da19c2102 | 20480 | synthetic:tools/synth_macosx.py --kind tar |
| synth-macosx.zip | f86330893620a05b79d243db7de96fc1303a82977af2efed571cc54063f661bc | 1887 | synthetic:tools/synth_macosx.py --kind zip |
| synth-now-mixed.now | e87810e9df1e0a663436531cc7ab2f34153b81fffcefd10b467ccbd7dc6f89ae | 7803 | synthetic:tools/synth_now.py |
| synth-os9-btoa.btoa | 084b016918298e544fe23e403799cf44979bf87f7d1d2dd88cba5496eb5cc24c | 731 | synthetic:tools/synth_os9.py --kind btoa |
| synth-os9-mime.mim | 394ebaa16ef4a21a972f69bfdde73ef3a44038b72041c6742413b2d12ffcefd6 | 1248 | synthetic:tools/synth_os9.py --kind mime |
| synth-os9-rar.rar | 0f3a316838cf548420de828977df1bfa5fe20a667a05446aaab7d0251c8401ad | 71 | synthetic:tools/synth_os9.py --kind rar |
| synth-os9-shar.shar | c22657e8e165a99a388b47ae52d9b65230bb90207c17356fb7e6d0a9213354f8 | 2186 | synthetic:tools/synth_os9.py --kind shar |
| synth-shar-packed.shar | 346b2649f6538507ae8c92c65cbd93dd7e521004badc78b230a8d08cea7ae11e | 1977 | synthetic:tools/synth_os9.py --kind sharz |
| synth-os9-ship.ship | 20932db390c2d0a744daaaa581180e58df5c25937661581cf6b1b690b937eced | 9827 | synthetic:tools/synth_os9.py --kind ship |
| synth-os9-yenc.yenc | 4ca78471d22e49e299c5127cd41f1b21f66a64168540430314ff52f311964a6a | 1382 | synthetic:tools/synth_os9.py --kind yenc |
| synth-packit-1.pit | 97e30f742867f12346937fae54cb9b274328602a5a9ee6801810e5e004183879 | 3385 | synthetic:tools/synth_pit.py --seed 1 |
| synth-packit-2.pit | 8c9fbb2e5a777c11937624ed5ed6885c59b730d27d8092a9dc7a9c0f6d877f7a | 3367 | synthetic:tools/synth_pit.py --seed 2 |
| synth-packit-3.pit | 3102287e41ab3fa714b8a2a0a62e00319773b95f7333f169dbb7769c1e5c35f5 | 3381 | synthetic:tools/synth_pit.py --seed 3 |
| synth-sit-fixhuf.sit | 230ccec1522c0ea3deb1140cacb76c2dae3716cf9d6e5b9e26219ad4000867e8 | 2601 | synthetic:tools/synth_sit6.py |
| synth-sit-rle90.sit | cdd044dcabffafe20f7dc54c9b9b28b0890330c528543e09cfe37e4e0b9d1b47 | 1287 | synthetic:tools/synth_sit1.py |
| synth-sit14.sit | dcd0d9ba3a466d32e01e0045b84ed819e28a655a5892914aba32edcdc14372e0 | 2149 | synthetic:tools/synth_sit14.py |
| synth-sqp-clear.pkg | 50c2e7427b9770e9105cf005fde82f238852ea0e2b8856a176ef22acd238f4da | 28667 | synthetic:tools/synth_sqp.py --case clear |
| synth-sqp-folder.pkg | 8685c68b16d7ff428b833aff1e59e3e50ceea3cf09bb68e0f16772d2dfdc7dc2 | 2343 | synthetic:tools/synth_sqp.py --case folder |
| synth-sqp-forks.pkg | 637d2aa7f5bdd3a712d3c0ef1d88aa16e998310f855d4050e3581078fa6eb8d2 | 2397 | synthetic:tools/synth_sqp.py --case forks |
| synth-sqp-meta.pkg | a6cf64040f5e0ce4aae13256714661363a626053a6e6fa3a74517c0e43824a44 | 1207 | synthetic:tools/synth_sqp.py --case meta |
| synth-sqp-plain.pkg | b1bf268f7f9ba09ae84eef4d4e3dd7a0768e8d294d91b52bc5d346efb3ffb773 | 3437 | synthetic:tools/synth_sqp.py --case plain |
| synth-sqp-stored.pkg | e972b130de618995f48e010de6e6004b01c84afdd044aed890ebb1325c9254f3 | 4681 | synthetic:tools/synth_sqp.py --case stored |
| synth-sqp-v0.pkg | 96c34bb8e7973ac830d6a71d3fdec426be186e07313bd6969d939b219ab8789a | 1331 | synthetic:tools/synth_sqp.py --case v0 |
| synth-uu-mac.uu | e2ac98889d442f3a3053a8c4d7be695c11f3b55accf79659f0c97d1172d9d705 | 3020 | synthetic:tools/synth_uu.py |
| syserrtable30.sit | d120343c034a72ab548824b63edef21572181505c8a6e3952a20397dfc4838fb | 24496 | http://www.nic.funet.fi/pub/mac/da/syserrtable30.sit |
| systemidle.sit | 99dcc13a87539f6fb212d43221a1eca6a96ab89804706ddb8bee5bc7b6eddfca | 18923 | http://www.nic.funet.fi/pub/mac/da/systemidle.sit |
| tads.cpt | 2f9241c98bbc293bee3f6a3950972648645ffac6a30500cca9c5f4d5ecab5672 | 177280 | http://www.nic.funet.fi/pub/mac/games/tads.cpt |
| tar-40b.hqx | 16a01e28e5d34e055f46f35f3cd60b789743fd981e874093ab40712e2c5014f6 | 41282 | http://www.nic.funet.fi/index/info-mac/cmp/tar-40b.hqx |
| tardis.cpt | 8d15f2f11aeb6e9baef887d97451441b8cc343f0b223cfd6666788a9fd5d3abc | 11136 | http://www.nic.funet.fi/pub/mac/comm/tardis.cpt |
| taxes-99.hqx | c526de590e270b081222719c4b36038787b900b7288a2f20bf0ab0f51838f816 | 44154 | http://www.nic.funet.fi/index/info-mac/data/taxes-99.hqx |
| taxtemplates1990.sit | 8883da64cea6e12ef5b97237b2e11cf5513b2a07e5fa260d2cbfd15cd1809c87 | 30464 | http://www.nic.funet.fi/pub/mac/util/taxtemplates1990.sit |
| teachtext-simpletext-20-xtnd.hqx | aa1abe82fb5002995c96a98ce635ac0bbd2d51006c21443e73722bd9586a51d2 | 17375 | http://www.nic.funet.fi/index/info-mac/cmp/teachtext-simpletext-20-xtnd.hqx |
| teacutil11.sit | 80d334ead63db303403af85a642efd7b5c5d02ad357e69f472fefed3f6e8afa5 | 12761 | http://www.nic.funet.fi/pub/mac/da/teacutil11.sit |
| telnet24tcp.sit | c1301cda665821583d59f4952840a9a89e619f57aed9ddfacac69402fe1efa8d | 172800 | http://www.nic.funet.fi/pub/mac/comm/telnet24tcp.sit |
| termulator203.sea | 64a48d65501208cf51b54f293b86b503987dc9f74d889ca159a6eaa0a9f525d0 | 85632 | http://www.nic.funet.fi/pub/mac/comm/termulator203.sea |
| terrain-man-20.hqx | 1a1907d7a0afcab5727b104980aabe9e15c6a03afa41894b271ab6fb02a4d301 | 242463 | http://www.nic.funet.fi/index/info-mac/cmp/terrain-man-20.hqx |
| text-converter-101.hqx | ad523a87e1b121ce94657e75caa34b47a67c5f71a3dfb2ba6b115fefd489be47 | 165546 | http://www.nic.funet.fi/index/info-mac/text/text-converter-101.hqx |
| the-perfect-word-as.hqx | 33d83ca74507f0eec1cf087d48062bd5af6b1c9d623c15340ea28e4f708ba0f4 | 23687 | http://www.nic.funet.fi/index/info-mac/cmp/the-perfect-word-as.hqx |
| thejournal091.sit | c33317af4cf5d2d39098195f9c368d14f5cb13e6b8ecd64a4a80df61c99bb749 | 82560 | http://www.nic.funet.fi/pub/mac/init/thejournal091.sit |
| theldrowmap.bin | 9b6f734435c10b003682933414c06e3a683feea4bd5f23058720c1add7fb82f2 | 38560 | http://www.nic.funet.fi/pub/mac/games/theldrowmap.bin |
| tidyitup.sit | b09bed60afcb8098ef5e9b97e7849b3a1724b003c3c7c10837864ca23fcf1b9c | 77954 | http://www.nic.funet.fi/pub/mac/appl/tidyitup.sit |
| timbuktu-iad-actions-10b1.hqx | c923e10718bda091d20171be700e82cb61a819aab023d3ee3c0be86c9dc90ad0 | 101436 | http://www.nic.funet.fi/index/info-mac/comm/timbuktu-iad-actions-10b1.hqx |
| togsndvol.sit | 6e2377bea2a6ad0575a17cadfb1da03a3cb4ed09aa537f12967f5a23ffe722b9 | 31616 | http://www.nic.funet.fi/pub/mac/fkey/togsndvol.sit |
| touchbase.cpt | dd3ea76220cebd8746d896ae34c88020e7047392bcc9ec40408faf640833679d | 114560 | http://www.nic.funet.fi/pub/mac/demo/touchbase.cpt |
| tpattdemo.sea | b81ce9de4aed9a53ea5510dba0bd076af3be75a53adb641aa9c614b338c8d688 | 209536 | http://www.nic.funet.fi/pub/mac/demo/tpattdemo.sea |
| trans-data.hqx | 0eccead1f168adfa7d515e9facb37d2a0cad7db0f5cd3ecbc88b09f67bcbc00e | 145295 | http://www.nic.funet.fi/index/info-mac/cmp/trans-data.hqx |
| translator-package-152-docs.hqx | ca1f75597142cf9ed2401e25a6a404e1920f0f9c234ee70989baab3c0ec00595 | 97625 | http://www.nic.funet.fi/index/info-mac/cmp/translator-package-152-docs.hqx |
| transline.cpt | c59359a4d1af905790fc636e542b31e80aeb782d54dc3baf1c72bf59e6ea33b6 | 29948 | http://www.nic.funet.fi/pub/mac/comm/transline.cpt |
| troi-clipsave-plug-in-11.hqx | 392da12d84e055b7bb7d5fbe6bf5b5b2be66180051be5970ca92cf9f66cac123 | 303014 | http://www.nic.funet.fi/index/info-mac/data/troi-clipsave-plug-in-11.hqx |
| typotapps-plustapps-20.hqx | a0fa91c585c9dfa1545c081a44b717bb314f109ae69f9400019e711fce401e6d | 283987 | http://www.nic.funet.fi/index/info-mac/font/typotapps-plustapps-20.hqx |
| un-uu-21.hqx | 878fff4ca2794d20e93bc54c8cbe449d21e394b1e71ca25612d6f8b91fea5c40 | 43987 | http://www.nic.funet.fi/index/info-mac/cmp/un-uu-21.hqx |
| unarj-221.hqx | d33fbb74204546f2ec6a6cb1c88157d1becf8757c5eeac1278b0e91449490ba9 | 65428 | http://www.nic.funet.fi/index/info-mac/cmp/unarj-221.hqx |
| unix-to-mac.hqx | e79641725018441d57b2ad69efb8c85c213c2ffe85eae4b0d1c1aa5e9ccc4304 | 70366 | http://www.nic.funet.fi/index/info-mac/cmp/unix-to-mac.hqx |
| unshar-111.hqx | e5a06a9a11bcdb6d8c9389340265f3e32a7405d3d59d4c2413bff4c8a98ecceb | 115223 | http://www.nic.funet.fi/index/info-mac/cmp/unshar-111.hqx |
| unstuff-msdos.hqx | 0b1b2193684ee5c797a33eaaa4feb173bd9613a22c5c9ca3cbff95863496ecff | 132737 | http://www.nic.funet.fi/index/info-mac/cmp/unstuff-msdos.hqx |
| unstuffit-307.hqx | 3b4239294fb26c70f3f8ed5f1495d5e58f02650ba900d83ab464d38a74764022 | 120846 | http://www.nic.funet.fi/index/info-mac/cmp/unstuffit-307.hqx |
| unxbin-unix.shar | 94e6d65f8df266a818e8c6e42d07ba2226c926f1993d60cbb978c1ade5378798 | 7877 | https://discmaster.textfiles.com/file/4612/alles%20voor%20internet.iso/MacInternet%E2%84%A2/Archive-tools/shar/unxbin-unix.shar |
| unzip101.sit | ceba1c3f655af025169a7dec22043ab9e7a0b64bf75d54ab0e60faa0c923e150 | 72946 | http://www.nic.funet.fi/pub/mac/arcers/unzip101.sit |
| utp.shk | 8614f41c0916291ae4c5afae239779b48fe2a940ed4c5df9d68340b986913dd8 | 14471 | http://mirrors.apple2.org.za/ftp.apple.asimov.net/images/gs/os/gsos/gno/utp.shk |
| uu-cat-10.hqx | a5d444729031b392a1bb948fb157af0f58729cfb48e20fe12772bbd6c6d32626 | 46179 | http://www.nic.funet.fi/index/info-mac/cmp/uu-cat-10.hqx |
| uu-parser-172.hqx | 93e86b61f6f66601080781db15abd2ccd85908fc7a5ced3c2eec85473b04ca1c | 109415 | http://www.nic.funet.fi/index/info-mac/cmp/uu-parser-172.hqx |
| uu-tool-24.hqx | 9698d90d530b34629ffb220bf81ae0f9a828eb7356a63ac05f6b37720a4d464d | 88121 | http://www.nic.funet.fi/index/info-mac/cmp/uu-tool-24.hqx |
| uu-undo-10.hqx | fbb3bdbd27380a9a8e4a45ce5b809a6915a31d8a5f549528fbef9095d7e884db | 59617 | http://www.nic.funet.fi/index/info-mac/cmp/uu-undo-10.hqx |
| uu-wild-dictcol.uu | 7bc8683fee6944a65fc8eecea9adbb156dc96a8b449138767e0e0415384ff8ec | 8116 | https://discmaster.textfiles.com/file/17149/TeX%20CD-ROM%20July%201995%20%28Disc%201%29%28Walnut%20Creek%29%281995%29.ISO/tex-k/tex-eplain-archive/text0036.txt |
| uu-wild-terrainman.uu | 9ef54ae763798605da98e16606d57c7d3748b45e1ebc5fcc57c6762d7ece5382 | 254084 | https://discmaster.textfiles.com/file/13892/L%27Effet%20Pommier%20-%20Volume%2001.iso/PAO%20%E2%81%84%20Graphisme%20%E2%81%84%20Multim%C3%A9dia/3D/Terrainman%202.0.1/Terrainman%20uuencode |
| weather-22.hqx | f48e424ad18857611fcd85d4b2e4b53bf90c1927e7c1821a5def5b877085d379 | 239956 | http://www.nic.funet.fi/index/info-mac/game/weather-22.hqx |
| wheresit14.sit | eae10e91450de017c85fefa97172d1d832a28eb795d197d06dbd6904b8b094dc | 66907 | http://www.nic.funet.fi/pub/mac/arcers/wheresit14.sit |
| windchooser.sit | d7c06c519403a7741c21830116888e76717f240a8128541f95ca15e5e64ece41 | 23769 | http://www.nic.funet.fi/pub/mac/cdev/windchooser.sit |
| works200bupd.bin | 8de5ae9057c2d3b41f8c093b7ab964281a8824352bc1b73d13965428672071ee | 8693 | http://www.nic.funet.fi/pub/mac/appl/works200bupd.bin |
| works200epatch.sit | 4efa0a7921663dd91893e474b4c1286938cb93f047faa8a3af6532ff49a5041a | 7936 | http://www.nic.funet.fi/pub/mac/appl/works200epatch.sit |
| x-bitmap.hqx | 0660dba7422c8e6bba5fd9ecd6e37bd8230cb82ea0fc90737e72d74c53c5915b | 15884 | http://www.nic.funet.fi/index/info-mac/cmp/x-bitmap.hqx |
| x-menu-15.hqx | 4930affcfb4991eb7ac23f6ea1b1ad475d37db02442a682fd8da97e1d799865f | 152369 | http://www.nic.funet.fi/index/info-mac/gui/x-menu-15.hqx |
| x-shelf-10.hqx | 30f90941e9e8d7ea866dd3d481fb2ea6bcdc7a4ce69dec2ca2c0b2f0215ae2f0 | 128964 | http://www.nic.funet.fi/index/info-mac/app/x-shelf-10.hqx |
| xferit15b4.sea | 566e46f98f8aa479697b533e78707ff39dc9bb377deb69cb437f016e52562e3f | 298880 | http://www.nic.funet.fi/pub/mac/comm/xferit15b4.sea |
| xform10b.bin | cb635ae6ced3a4c423e2bb1ff934be351508a442d17e3b8cd5de0f4add728d3b | 68227 | http://www.nic.funet.fi/pub/mac/util/xform10b.bin |
| xmasbeeps.sit | e493eefce2a68f57ca196ee9279b95dce806501a1d0f5a0a3c2ae7eeb75c9dfb | 286352 | http://www.nic.funet.fi/pub/mac/sound/xmasbeeps.sit |
| yammer.bin | bfcdedd3d3be1dc95ebd498765e74b5f14c865a6d65e11c53a31b124da88ad8a | 17792 | http://www.nic.funet.fi/pub/mac/comm/yammer.bin |
| yp-circuits-cc-20.hqx | 8bbf095eb14d4261d9ee93dbd81a165981bc68b65eb39dd2a2a8be4043955637 | 277425 | http://www.nic.funet.fi/index/info-mac/sci/yp-circuits-cc-20.hqx |
| yp-magnetic-force-10.hqx | de044e621ddb43a5d33c3b2840eb56dbc8383a23fa9ed0aa9ba98ba6dc24ffaa | 258869 | http://www.nic.funet.fi/index/info-mac/sci/yp-magnetic-force-10.hqx |
| zkandisys70.sea | a5d67bece18fa302a651a2968e87219755f756f490f49dfc1445f290ba8774dd | 21120 | http://www.nic.funet.fi/pub/mac/comm/zkandisys70.sea |
| zkanditerm30.sea | cc3c0f6a62a08331be36afde48ea79a8b50a8a4b1234bf00736c32863f83306e | 124416 | http://www.nic.funet.fi/pub/mac/comm/zkanditerm30.sea |
| zterm09.cpt | 92a3c7cd2dc665787d23029cc57bc18b9ee0c098da05cedf0212c63cdeacd3f3 | 189824 | http://www.nic.funet.fi/pub/mac/comm/zterm09.cpt |
| hcx-wild-simpleto.hcx | f491262d12cf554fa1fbabcc1e687117be00a2a047b75c5e6ce7754ce6b63b56 | 16069 | https://discmaster.textfiles.com/file/6950/carousel.iso/mactosh/lang/simpleto.hcx |
| hcx-wild-xlisp.hcx | 46550f25de037d9b21ed0f71e6123acb23e1fd32cd0202ef1730a2302a71187f | 72559 | https://discmaster.textfiles.com/file/6950/carousel.iso/mactosh/lang/xlisp.hcx |
| hcx-wild-xlisptin.hcx | 666eb3812f7f0d18831b534218d9f6e12850183c952e54ac0cd7f6eb2bf7bc91 | 66399 | https://discmaster.textfiles.com/file/6950/carousel.iso/mactosh/lang/xlisptin.hcx |
| dl-wild-xlispold.dl | 25f11681885e6e89888c97998950669bbb39607abfe38c9e2bd87c9d21b51070 | 75641 | https://discmaster.textfiles.com/file/6950/carousel.iso/mactosh/lang/xlispold.dl |
| derived-bh2-XF.hcx | 79ca8ae6458dcd1b3d0089c495d8096dd46ac51e9f6afa7caac208348ddc3a03 | 3680 | derived:hfsvol:specimens/binhex2/volume.img:r:Hex:XF.hcx |
| derived-bh2-XF.hex | ec6d579a3d1fd1fdb8313acc3cd6ebeebfdf8ab14e3789293d027e02a9f5256f | 5237 | derived:hfsvol:specimens/binhex2/volume.img:r:Hex:XF.hex |
| derived-bh2-XFlf.hex | 799cc4f55bb463afa6772dc4e5ecf5e5c5adf350046d90c6618f6558936e7455 | 5323 | derived:hfsvol:specimens/binhex2/volume.img:r:Hex:XFlf.hex |
| derived-bh2-YN.hex | 895dd0a0b8e836d71f71457b2664b1666475371f8bf7ceab0e3cb22f10725fde | 7699 | derived:hfsvol:specimens/binhex2/volume.img:r:Hex:YN.hex |
| mar-wild-mar020.mar | be3cdc10f87e1fd15acc4d8faee46d3268c669ce99d38e0d7f74a8763b63bf8e | 192896 | lzip+http://www.hampa.ch/pub/pce/misc/mar-0.2.0.mar.lz |
| mar-wild-mar020src.mar | 322edb3fcbeb8162f858d510ab8c359dff3a00d613bd2eff478571e45a8112c6 | 715264 | lzip+http://www.hampa.ch/pub/pce/misc/mar-0.2.0-src.mar.lz |
| mar-twin-mar020.sit | bbc462d45ed4171ef0321d92f72b1245ee2bdad73bbd0f9adf6f7c77ecaaf6c6 | 129689 | http://www.hampa.ch/pub/pce/misc/mar-0.2.0.sit |
| mar-twin-mar020src.sit | 77c24ddfc7c41c8e2e23b8a95f69cad29782a8893cf9955800bcbb5ef4d2f9ed | 247671 | http://www.hampa.ch/pub/pce/misc/mar-0.2.0-src.sit |
| synth-mar-single.mac | 6abf81aac73cb19ac756c52e911ac4524bb29e07a5657f8bf082e57f4a378ab0 | 4096 | synthetic:tools/synth_mar.py --case single |
| synth-mar-tree.mar | b6778539e451046f863288ddb18b72a4c1fc738015c58ff7bd4fcef50bbc4946 | 9856 | synthetic:tools/synth_mar.py --case tree |
| synth-mar-tree.mar.lz4 | e98824a5efa43040f7c08deba2ce53df505647b2d849b609d2924c721f559e05 | 817 | synthetic:tools/synth_lz4.py fixtures/synth-mar-tree.mar --block 7 --content-checksum |
| synth-mar020.mar.lz4 | 33b808060c0ab5d7f5d644b65e4c8e08a121f246ffa3d209f1717ddadd5b6018 | 74922 | synthetic:tools/synth_lz4.py fixtures/mar-wild-mar020.mar --block 4 --linked --content-checksum --block-checksum |
| tome-wild-install7 | 6cc5e41b12598250984f555c6325af42989e0f0fdc8dbad7ad3610a92ac96611 | 851141 | derived:hfsvol:macosinstall755.dsk:r:files:Install:Install Disk 7:Installation Tome 7 |
| tome-wild-install3 | 5f87b259ed4c8a0e66a48b939a624543201cec1391d156b5e1572c3a1b4955ea | 491170 | derived:hfsvol:macosinstall755.dsk:r:files:Install:Install Disk 3:Installation Tome 3 |
| tomeparts-wild-install3.bin | 2e01fa92a37b4e94696428ffd5a3ad731b0bfcc25bef4c54cf6de357b6d1785d | 1381760 | derived:hfsvol:macosinstall755.dsk:m:files:Install:Install Disk 3:Installation Tome 3 |
| ircp-wild-update1.bin | bbb0d67333137043db2d6ed81ae3f5efd8f46613515e6d3059abfb68c56e9f94 | 217472 | derived:hfsvol:../elmac7/El Mac 7.iso:m:Actualiz. 2.0 para Sistema 7.5:Actualiz. 2.0 para Sistema 7.5:Inst 7.5 Update 2.0 E :Actualización 2.0 - 1:Actualización Tomo 1 |
| ircp-wild-applechancery.bin | cd2d1f579d0c2bb6cf6506d12f417a10d451a2afd75fc55b6bdc892b86dfc2fd | 157184 | derived:hfsvol:../elmac7/El Mac 7.iso:m:Actualiz. 2.0 para Sistema 7.5:Extras Actualiz. 2.0:QuickDraw™ GX 1.1.3:QuickDraw™ GX 2:Apple Chancery |
| ircp-wild-skia.bin | f22e89584b3b631b78051aa2148a9593d65f26d0ac3bae1ec5bf90cb7d42703b | 309376 | derived:hfsvol:../elmac7/El Mac 7.iso:m:Actualiz. 2.0 para Sistema 7.5:Extras Actualiz. 2.0:QuickDraw™ GX 1.1.3:QuickDraw™ GX 2:Skia |
| ircp-wild-tektonplus.bin | 4d9d9cc450823caaec4533fbd67c7d844d8dca012befca86e800c37570f35eac | 109824 | derived:hfsvol:../elmac7/El Mac 7.iso:m:Actualiz. 2.0 para Sistema 7.5:Extras Actualiz. 2.0:QuickDraw™ GX 1.1.3:Utilidades para Adobe:Tekton Plus |
| ircp-wild-hoeflertext.bin | bb3813f9cb068999c3c945e345d9c73db8a7ce1320e799ef658771f0772e454a | 579328 | derived:hfsvol:../elmac7/El Mac 7.iso:m:Actualiz. 2.0 para Sistema 7.5:Extras Actualiz. 2.0:QuickDraw™ GX 1.1.3:Instalación:Módulos del instalador:Hoefler Text |
| ircp-wild-networkitems.bin | b02585e365d6d6317dabc4cbe8e65ab43e221edd0cfbaa468858829744d0b15d | 170112 | derived:hfsvol:../elmac7/El Mac 7.iso:m:Actualiz. 2.0 para Sistema 7.5:Actualiz. 2.0 para Sistema 7.5:Inst 7.5 Update 2.0 E :Actualización 2.0 - 13:Network Software Installer:AppleTalk Files:Compressed Network Items |
| tome-wild-modemscripts | 7c02eb63130268505a79f3922b079b15f410c2aebed296379b63a35ff76cc4df | 230867 | derived:hfsvol:../macos86/MacOS8.6.iso:r:Full Install Pieces:Software Installers:ARA Client Only:ARA Client Install 2:Modem Scripts Archive |
| tome-wild-websharing | 8bc5b0d1e727fbc1b9b0710370cda1beee456cc788a0f2334a6586c996d625d7 | 588005 | derived:hfsvol:../macos86/MacOS8.6.iso:r:Full Install Pieces:Software Installers:Personal Web Sharing:WebSharing.Tome |
| sit5v3-stuff520.sit | 806ad14fb16324e9891d05e31207bef24968722437e3ada90a41b64f6304ff8c | 2218 | derived:cache:specimens/sit5v3/sit5v3-stuff520.sit |
| sit14-wild-sitdlx703.sit | 37e0852118238874fdaba42a493631d2448badc8d70895876bef4018ea4edb07 | 12413314 | derived:hfsvol:../sitdlx703/StuffItDeluxe_7_0_3.toast:r:StuffIt DLX 703 Classic Install |
