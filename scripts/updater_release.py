#!/usr/bin/env python3
"""Release files for the in-game updater (docs/UPDATER.md).

  updater_release.py installed <syndicate dir> --version V [--commit C] -o installed.json
      the file list a package ships as syndicate/updater/installed.json (path, size, sha256)
  updater_release.py manifest <release zip> --version V [--commit C] [--remove FILE] [--previous FILE ...]
                     -o manifest.json
      every file under syndicate/ in the zip: path, size, sha256 and where its data is in the zip (offset, length,
      store / deflate), so the game downloads exactly the files that changed with HTTP Range requests.
      --previous: earlier releases' file lists (manifest.json, installed.json or a package's manifest.sha256): the
      files players edit (KEEP_USER_CHANGES) list the versions those shipped (shipped_sha256), so an install without
      installed.json still gets an unedited one replaced; their names that differ from this release's only in case
      (a case-only rename) go on the remove list, so a case-sensitive install (Linux) does not keep both names
      --remove: game paths to delete (old files no installed.json lists); a case-only variant of a shipped name is
      allowed (the game removes it only where it is a separate file, never the new file on Windows)
  updater_release.py sign <manifest.json> --slhdsa (--key PEM_FILE | --key-env VAR) [-o manifest.json.slhdsa]
      SLH-DSA-SHA2-256s signature (FIPS 205, pure, empty context; 29,792 bytes), the one the game checks; needs
      OpenSSL 3.5 or newer, refuses any other key type, checks the signature with the key's public half. The key is
      never printed (VAR holds the PEM text, e.g. the secret SBO_UPDATE_SLHDSA_KEY)
  updater_release.py sign <manifest.json> (--key PEM_FILE | --key-env VAR) [-o manifest.json.sig]
      Ed25519 signature (64 bytes, secret SBO_UPDATE_SIGNING_KEY) for games before 2.3.0; only while
      SBO_UPDATE_LEGACY_ED25519 is ON in src/cl_dll/updater/updater.cmake
  updater_release.py verify <manifest.json> <manifest.json.slhdsa> --slhdsa --pubkey HEX128
  updater_release.py verify <manifest.json> <manifest.json.sig> [--pubkey HEX64]
      Ed25519; the public key defaults to ED25519_LEGACY_PUBKEY (the key games before 2.3.0 carry)
  updater_release.py pubkey [--slhdsa] (--key PEM_FILE | --key-env VAR)
      the public key in hex: 128 digits (SLH-DSA, CMake's SBO_UPDATE_SLHDSA_PUBKEY) or 64 (Ed25519)
  updater_release.py zip <folder> -o <zip>
      a zip of <folder>'s contents (deflate), for test releases
  updater_release.py publish <tag> <dir> [--notes NOTES.md] [--prerelease] [--title T] [--repo owner/name]
      a draft release <tag> with every sbo-*.zip, SHA256SUMS, manifest.json, manifest.json.slhdsa and (while
      SBO_UPDATE_LEGACY_ED25519 is ON) manifest.json.sig in <dir>, refused before anything is created when one of
      them is missing (or manifest.json.sig is there with the switch OFF); once
      every asset is on it (name and size checked) it is published in one step and marked Latest
      (releases/latest/download/... points at it); a --prerelease is never Latest; --repo defaults to
      SBO_UPDATE_REPO in src/cl_dll/updater/updater.cmake (the one place the repository is named)
      the release text is the tag's section of CHANGELOG.md (see notes), or the file --notes names
  updater_release.py notes <version> [--no-link] [--repo owner/name]
      prints a version's section of CHANGELOG.md: the text under "## [x.y.z]" without the heading, then a line
      linking the full changelog on GitHub (--no-link leaves it out); "v2.1.0" and "2.1.0" both work, and a
      pre-release (2.1.0-rc1) without its own section takes 2.1.0's; fails when the section is missing or empty.
      With SBO_UPDATE_LEGACY_ED25519 OFF the text ends with NO_AUTO_UPDATE_COMMENT, hidden on GitHub's page: games
      before 2.3.0 (which cannot check SLH-DSA) see "[no auto-update]" and send the player to the download page.
      Fails when a line of a section after OLD_WINDOW_LAST_VERSION is longer than OLD_WINDOW_LINE_MAX
  updater_release.py check-changelog
      CHANGELOG.md parses: valid version headings, newest first, no empty groups or sections, the newest version
      equals project(VERSION) in CMakeLists.txt, and no line of the newest section is longer than OLD_WINDOW_LINE_MAX
      (unless that section is OLD_WINDOW_LAST_VERSION or older)

Files players edit keep their changes on update (keep_user_changes): KEEP_USER_CHANGES below.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PREFIX = "syndicate/"
# these keep a player's edits; the new version is written beside them as <name>.new
KEEP_USER_CHANGES = {"server.cfg", "listenserver.cfg", "mapcycle.txt", "motd.txt", "user.scr", "settings.scr"}
# the Ed25519 public key games before 2.3.0 carry; their releases' manifest.json.sig is checked against it
ED25519_LEGACY_PUBKEY = "a69945cca320a9dc327585284d9a423d93950dbbf049627311e6c999aaf964d8"
# SLH-DSA-SHA2-256s: SubjectPublicKeyInfo DER header (OID 2.16.840.1.101.3.4.3.24) before the 64-byte key
SLHDSA_SPKI_PREFIX = bytes.fromhex("3050300b0609608648016503040318034100")
SLHDSA_PUBKEY_BYTES = 64
SLHDSA_SIG_BYTES = 29792
# games before 2.3.0 install nothing from a release whose text holds "[no auto-update]"; the comment hides it on GitHub
NO_AUTO_UPDATE_COMMENT = "<!-- [no auto-update] -->"
# the notes games read (MAX_NOTES_BYTES in src/cl_dll/updater/updater_core.h): the comment must be inside them
MAX_NOTES_BYTES = 64 * 1024
# The update window of games 2.0.0 to 2.3.0 shows at most 511 characters (UTF-16 units) of one text run and drops the
# rest with the run's line break. A run is at most one changelog line plus two line breaks, so a line of a newer
# section may be at most 509 characters; OLD_WINDOW_LINE_MAX keeps a margin below that. Sections up to
# OLD_WINDOW_LAST_VERSION are released and not checked.
OLD_WINDOW_LINE_MAX = 480
OLD_WINDOW_LAST_VERSION = "2.3.0"
UPDATER_CMAKE = os.path.join(ROOT, "src/cl_dll/updater/updater.cmake")
VERSION_RE = re.compile(r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z.-]+)?$")


def die(msg):
    sys.stderr.write(msg + "\n")
    sys.exit(1)


def check_version(v):
    if not VERSION_RE.match(v):
        die("bad version %r (x.y.z or x.y.z-pre)" % v)


def safe_path(p):
    parts = p.split("/")
    return (p and not p.startswith("/") and "\\" not in p and ":" not in p and len(p) < 200
            and all(x not in ("", ".", "..") and not x.endswith((".", " ")) for x in parts)
            and parts[0].lower() != "updater" and all(0x20 <= ord(c) < 0x7F for c in p))


def file_entry(path, data):
    e = {"path": path, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    if path.lower() in KEEP_USER_CHANGES:
        e["keep_user_changes"] = True
    return e


def cmd_installed(a):
    check_version(a.version)
    files = []
    for dirpath, dirs, names in os.walk(a.dir):
        dirs.sort()
        for n in sorted(names):
            full = os.path.join(dirpath, n)
            rel = os.path.relpath(full, a.dir).replace(os.sep, "/")
            if rel.split("/")[0].lower() == "updater" or rel == "config.cfg":
                continue
            if not safe_path(rel):
                die("unsafe path in the game folder: %r" % rel)
            with open(full, "rb") as f:
                files.append(file_entry(rel, f.read()))
    files.sort(key=lambda e: e["path"])
    write_json(a.out, {"format": 1, "version": a.version, "commit": a.commit or "", "files": files})


def write_json(path, obj):
    text = json.dumps(obj, indent=1, sort_keys=False) + "\n"
    with open(path, "w", newline="\n") as f:
        f.write(text)


def cmd_manifest(a):
    check_version(a.version)
    zsize = os.path.getsize(a.zip)
    files, seen = [], set()
    with open(a.zip, "rb") as raw, zipfile.ZipFile(a.zip) as z:
        for info in z.infolist():
            if info.is_dir() or not info.filename.startswith(PREFIX):
                continue
            rel = info.filename[len(PREFIX):]
            if rel.split("/")[0].lower() == "updater" or rel == "config.cfg":
                continue
            if not safe_path(rel):
                die("unsafe path in the zip: %r" % info.filename)
            if rel.lower() in seen:
                die("duplicate (case-insensitive) path: %r" % rel)
            seen.add(rel.lower())
            if info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                die("%s: compression %d (only store / deflate)" % (rel, info.compress_type))
            if info.flag_bits & 0x1:
                die("%s: encrypted" % rel)
            # the data starts after the LOCAL header (its name / extra lengths may differ from the central directory)
            raw.seek(info.header_offset)
            hdr = raw.read(30)
            sig, _, _, _, _, _, _, _, _, nlen, xlen = struct.unpack("<IHHHHHIIIHH", hdr)
            if sig != 0x04034B50:
                die("%s: bad local header" % rel)
            off = info.header_offset + 30 + nlen + xlen
            data = z.read(info)
            e = file_entry(rel, data)
            e["zip_offset"] = off
            e["zip_size"] = info.compress_size
            e["method"] = "deflate" if info.compress_type == zipfile.ZIP_DEFLATED else "store"
            if off + info.compress_size > zsize:
                die("%s: data past the end of the zip" % rel)
            files.append(e)
    # earlier shipped versions of the kept files; earlier names that differ from this release's only in case
    exact = {e["path"] for e in files}
    shipped, renamed = {}, {}
    for prev in a.previous or []:
        for path, sha in read_file_list(prev):
            if path.lower() in KEEP_USER_CHANGES:
                shipped.setdefault(path.lower(), set()).add(sha)
            if path.lower() in seen and path not in exact and safe_path(path):
                renamed.setdefault(path, sha)
    for e in files:
        if e.get("keep_user_changes"):
            old = sorted(h for h in shipped.get(e["path"].lower(), ()) if h != e["sha256"])
            if old:
                e["shipped_sha256"] = old
    # remove entries: old files no installed.json lists. A file of this release under another case (a case-only
    # rename) is allowed: the game removes the old name only where it is a file of its own (a case-sensitive file
    # system), never the new file on Windows
    remove = []
    if a.remove:
        with open(a.remove) as f:
            for line in f:
                p = line.strip()
                if not p or p.startswith("#"):
                    continue
                if not safe_path(p) or p in exact:
                    die("bad remove entry %r" % p)
                remove.append({"path": p})
    listed = {r["path"] for r in remove}
    for p in sorted(renamed):
        if p not in listed:
            remove.append({"path": p, "sha256": renamed[p]})
    files.sort(key=lambda e: e["path"])
    write_json(a.out, {"format": 1, "version": a.version, "commit": a.commit or "", "zip": os.path.basename(a.zip),
                       "zip_size": zsize, "files": files, "remove": remove})
    print("%s: %d files, %d to remove, zip %d bytes" % (a.out, len(files), len(remove), zsize))


def read_file_list(path):
    """(path, sha256) pairs of manifest.json / installed.json / manifest.sha256 (sha256sum format)"""
    with open(path) as f:
        text = f.read()
    if text.lstrip().startswith("{"):
        return [(e["path"], e["sha256"]) for e in json.loads(text)["files"]]
    out = []
    for line in text.splitlines():
        m = re.match(r"^([0-9a-f]{64}) [ *](.+)$", line.strip())
        if m:
            out.append((m.group(2), m.group(1)))
    return out


class KeyFile:
    """The private key as a file openssl can read: the given file, or a 0600 temp file from an environment variable"""

    def __init__(self, a):
        self.a, self.tmp = a, None

    def __enter__(self):
        if self.a.key:
            return self.a.key
        pem = os.environ.get(self.a.key_env or "", "")
        if "PRIVATE KEY" not in pem:
            die("no key: %s is not set or holds no PEM private key" % (self.a.key_env or "--key-env"))
        fd, self.tmp = tempfile.mkstemp(prefix="sbo-key-")
        os.chmod(self.tmp, 0o600)
        with os.fdopen(fd, "w") as f:
            f.write(pem if pem.endswith("\n") else pem + "\n")
        return self.tmp

    def __exit__(self, *exc):
        if self.tmp:
            os.remove(self.tmp)


def openssl(args, inp=None):
    if not shutil.which("openssl"):
        die("openssl is needed")
    r = subprocess.run(["openssl"] + args, input=inp, capture_output=True)
    if r.returncode != 0:
        # openssl's own message, never the key
        lines = r.stderr.decode(errors="replace").strip().splitlines()
        die("openssl %s failed: %s" % (args[0], lines[-1] if lines else "?"))
    return r.stdout


def openssl_version():
    """(major, minor, patch) of the openssl on PATH"""
    out = openssl(["version"]).decode(errors="replace")
    m = re.match(r"OpenSSL (\d+)\.(\d+)\.(\d+)", out)
    if not m:
        die("cannot read the OpenSSL version from %r" % out.strip()[:80])
    return tuple(int(x) for x in m.groups())


def need_slhdsa_openssl():
    v = openssl_version()
    if v < (3, 5, 0):
        die("SLH-DSA needs OpenSSL 3.5 or newer; this is %d.%d.%d" % v)


def slhdsa_pubkey_of(key):
    """The 64-byte public key of a PEM private key file; dies unless it is SLH-DSA-SHA2-256s"""
    der = openssl(["pkey", "-in", key, "-pubout", "-outform", "DER"])
    if len(der) != len(SLHDSA_SPKI_PREFIX) + SLHDSA_PUBKEY_BYTES or not der.startswith(SLHDSA_SPKI_PREFIX):
        die("the key is not an SLH-DSA-SHA2-256s key")
    return der[len(SLHDSA_SPKI_PREFIX):]


def verify_file(spki, manifest, sig):
    """openssl's check of sig over manifest with a public key (SubjectPublicKeyInfo DER)"""
    with tempfile.TemporaryDirectory() as t:
        p = os.path.join(t, "pub.der")
        with open(p, "wb") as f:
            f.write(spki)
        r = subprocess.run(["openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER", "-inkey", p,
                            "-in", manifest, "-sigfile", sig], capture_output=True)
    return r.returncode == 0


def cmd_sign(a):
    if a.slhdsa:
        need_slhdsa_openssl()
        out = a.out or a.manifest + ".slhdsa"
        with KeyFile(a) as key:
            pub = slhdsa_pubkey_of(key)
            openssl(["pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", a.manifest, "-out", out])
        if os.path.getsize(out) != SLHDSA_SIG_BYTES:
            os.remove(out)
            die("unexpected signature size (not %d bytes)" % SLHDSA_SIG_BYTES)
        if not verify_file(SLHDSA_SPKI_PREFIX + pub, a.manifest, out):
            os.remove(out)
            die("the new signature does not verify with the key's public half")
        print("signed (SLH-DSA-SHA2-256s): %s" % out)
        return
    out = a.out or a.manifest + ".sig"
    with KeyFile(a) as key:
        openssl(["pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", a.manifest, "-out", out])
    if os.path.getsize(out) != 64:
        die("unexpected signature size")
    print("signed (Ed25519): %s" % out)


def cmd_pubkey(a):
    if a.slhdsa:
        need_slhdsa_openssl()
        with KeyFile(a) as key:
            print(slhdsa_pubkey_of(key).hex())
        return
    with KeyFile(a) as key:
        der = openssl(["pkey", "-in", key, "-pubout", "-outform", "DER"])
    print(der[-32:].hex())


def parse_hex(text, nbytes):
    if not re.fullmatch(r"[0-9a-fA-F]{%d}" % (nbytes * 2), text or ""):
        die("the public key is %d hex digits" % (nbytes * 2))
    return bytes.fromhex(text)


def cmd_verify(a):
    if a.slhdsa:
        need_slhdsa_openssl()
        if not a.pubkey:
            die("verify --slhdsa needs --pubkey (128 hex digits)")
        pub = parse_hex(a.pubkey, SLHDSA_PUBKEY_BYTES)
        if os.path.getsize(a.sig) != SLHDSA_SIG_BYTES:
            die("signature does NOT match (%s is not %d bytes)" % (a.sig, SLHDSA_SIG_BYTES))
        spki = SLHDSA_SPKI_PREFIX + pub
    else:
        # SubjectPublicKeyInfo for Ed25519 + the raw key
        spki = bytes.fromhex("302a300506032b6570032100") + parse_hex(a.pubkey or ED25519_LEGACY_PUBKEY, 32)
    if not verify_file(spki, a.manifest, a.sig):
        die("signature does NOT match")
    print("signature OK (%s)" % ("SLH-DSA-SHA2-256s" if a.slhdsa else "Ed25519"))


def cmd_zip(a):
    n = 0
    with zipfile.ZipFile(a.out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for dirpath, dirs, names in os.walk(a.folder):
            dirs.sort()
            for name in sorted(names):
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, a.folder).replace(os.sep, "/")
                z.write(full, rel)
                n += 1
    print("%s: %d files" % (a.out, n))


CHANGELOG = os.path.join(ROOT, "CHANGELOG.md")
# "## [2.1.0]" or "## [2.0.0] - 2026-11-06"
SECTION_RE = re.compile(r"^## \[([^\]]*)\](?: - (\d{4}-\d{2}-\d{2}))?\s*$")
GROUPS = ("New", "Changed", "Fixed", "Removed", "For mappers", "For server operators")


def parse_changelog(text):
    """[(version, date or None, body lines)] in file order; raises ValueError on a malformed file."""
    sections, cur = [], None
    for n, line in enumerate(text.splitlines(), 1):
        if line.startswith("## "):
            m = SECTION_RE.match(line)
            if not m or not VERSION_RE.match(m.group(1)):
                raise ValueError("line %d: bad version heading %r (\"## [x.y.z]\" or \"## [x.y.z] - YYYY-MM-DD\")" % (n, line))
            cur = (m.group(1), m.group(2), [])
            sections.append(cur)
        elif line.startswith("# ") and sections:
            raise ValueError("line %d: a second title inside the changelog" % n)
        elif cur:
            cur[2].append(line)
    return sections


def version_key(v):
    m = VERSION_RE.match(v)
    return (int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4) is None, m.group(4) or "")


def utf16_len(s):
    return sum(2 if ord(c) > 0xFFFF else 1 for c in s)


def long_lines(version, body):
    """Problems with the lines of <version>'s section the update window of games up to OLD_WINDOW_LAST_VERSION would
    cut ([] = fine, or the section is that version or older)."""
    if version_key(version) <= version_key(OLD_WINDOW_LAST_VERSION):
        return []
    return ["[%s]: a line is %d characters, over %d (the update window of games up to %s cuts it): %r" %
            (version, utf16_len(line), OLD_WINDOW_LINE_MAX, OLD_WINDOW_LAST_VERSION, line[:60] + "...")
            for line in body if utf16_len(line) > OLD_WINDOW_LINE_MAX]


def check_changelog_text(text, version=None):
    """Problems found in a changelog text ([] = fine); version: the version the build packages."""
    try:
        sections = parse_changelog(text)
    except ValueError as e:
        return [str(e)]
    errs = []
    if not sections:
        return ["no version sections"]
    seen = set()
    for i, (v, _, body) in enumerate(sections):
        if v in seen:
            errs.append("[%s]: listed twice" % v)
        seen.add(v)
        if i and version_key(v) >= version_key(sections[i - 1][0]):
            errs.append("[%s]: not older than [%s] above it (newest first)" % (v, sections[i - 1][0]))
        group, entries, any_entry = None, 0, False
        for line in body + ["### <end>"]:
            if line.startswith("### "):
                if group is not None and entries == 0:
                    errs.append("[%s]: empty group %r" % (v, group))
                group, entries = line[4:].strip(), 0
                if group != "<end>" and group not in GROUPS:
                    errs.append("[%s]: unknown group %r (one of: %s)" % (v, group, ", ".join(GROUPS)))
            elif line.startswith("- "):
                if group is None:
                    errs.append("[%s]: an entry before the first group" % v)
                entries += 1
                any_entry = True
            elif line.strip() and not line.startswith("  "):
                errs.append("[%s]: not an entry or a group heading: %r" % (v, line))
        if not any_entry:
            errs.append("[%s]: no entries" % v)
        if i == 0:
            errs.extend(long_lines(v, body))
    if version is not None and sections[0][0] != version:
        errs.append("the newest section is [%s], the build packages %s (project(VERSION) in CMakeLists.txt)" %
                    (sections[0][0], version))
    return errs


def project_version():
    with open(os.path.join(ROOT, "CMakeLists.txt")) as f:
        m = re.search(r"^project\(\s*\w+\s+VERSION\s+(\d+\.\d+\.\d+)", f.read(), re.M)
    if not m:
        die("no project(... VERSION x.y.z) in CMakeLists.txt")
    return m.group(1)


def changelog_notes(version, repo=None, link=True, path=None):
    """The release text for <version>: its CHANGELOG.md section without the heading, plus a full-changelog link."""
    path = path or CHANGELOG
    version = version[1:] if version.startswith("v") else version
    check_version(version)
    try:
        with open(path, encoding="utf-8") as f:
            sections = parse_changelog(f.read())
    except OSError as e:
        die("cannot read %s: %s" % (path, e))
    except ValueError as e:
        die("%s: %s" % (path, e))
    found = dict((v, body) for v, _, body in sections)
    body = found.get(version)
    if body is None and "-" in version:
        body = found.get(version.split("-", 1)[0])  # a pre-release uses its release's section
    if body is None:
        die("%s has no section \"## [%s]\"; add the release's changes there (or pass --notes)" % (path, version))
    text = "\n".join(body).strip("\n")
    if not any(line.startswith("- ") for line in body):
        die("the section \"## [%s]\" in %s is empty" % (version, path))
    errs = long_lines(version, body)
    if errs:
        die("%s: %s; split it into shorter entries" % (path, "; ".join(errs)))
    if link:
        text += "\n\n[Full changelog](https://github.com/%s/blob/main/CHANGELOG.md)" % (repo or default_repo())
    if not legacy_ed25519():
        text += "\n\n" + NO_AUTO_UPDATE_COMMENT
        if len((text + "\n").encode("utf-8")) > MAX_NOTES_BYTES:
            die("the release text is over %d bytes: games before 2.3.0 would not read the hidden %s at its end"
                % (MAX_NOTES_BYTES, NO_AUTO_UPDATE_COMMENT))
    return text + "\n"


def cmd_notes(a):
    sys.stdout.write(changelog_notes(a.version, a.repo, not a.no_link))


def cmd_check_changelog(a):
    with open(CHANGELOG, encoding="utf-8") as f:
        errs = check_changelog_text(f.read(), project_version())
    for e in errs:
        sys.stderr.write("CHANGELOG.md: %s\n" % e)
    if errs:
        sys.exit(1)
    print("CHANGELOG.md: ok (newest [%s])" % project_version())


def legacy_ed25519():
    """SBO_UPDATE_LEGACY_ED25519 in updater.cmake: True while releases also carry the Ed25519 manifest.json.sig"""
    with open(UPDATER_CMAKE) as f:
        m = re.search(r"^set\(SBO_UPDATE_LEGACY_ED25519 (ON|OFF)\)", f.read(), re.M)
    if not m:
        die("no set(SBO_UPDATE_LEGACY_ED25519 ON|OFF) in src/cl_dll/updater/updater.cmake")
    return m.group(1) == "ON"


def default_repo():
    with open(UPDATER_CMAKE) as f:
        m = re.search(r'set\(SBO_UPDATE_REPO "([^"]*)"', f.read())
    if not m or not m.group(1):
        die("no SBO_UPDATE_REPO default in src/cl_dll/updater/updater.cmake; pass --repo")
    return m.group(1)


def cmd_publish(a):
    repo = a.repo or default_repo()
    legacy = legacy_ed25519()
    signed = ("manifest.json", "manifest.json.slhdsa") + (("manifest.json.sig",) if legacy else ())
    files = sorted(os.path.join(a.dir, f) for f in os.listdir(a.dir)
                   if (f.startswith("sbo-") and f.endswith(".zip")) or f in signed + ("SHA256SUMS",))
    names = [os.path.basename(f) for f in files]
    missing = [n for n in signed + ("SHA256SUMS",) if n not in names]
    if missing:
        die("%s has no %s" % (a.dir, ", ".join(missing)))
    if not legacy and os.path.exists(os.path.join(a.dir, "manifest.json.sig")):
        die("SBO_UPDATE_LEGACY_ED25519 is OFF, but %s holds manifest.json.sig: no release is signed with Ed25519 any more"
            % a.dir)
    if os.path.getsize(os.path.join(a.dir, "manifest.json.slhdsa")) != SLHDSA_SIG_BYTES:
        die("manifest.json.slhdsa is not %d bytes" % SLHDSA_SIG_BYTES)
    with open(os.path.join(a.dir, "manifest.json")) as f:
        m = json.load(f)
    if a.tag != "v" + m["version"]:
        die("tag %s does not match the manifest's version %s" % (a.tag, m["version"]))
    if m["zip"] not in names:
        die("the manifest names %s, which is not in %s" % (m["zip"], a.dir))
    notes = a.notes
    if not notes:
        # the tag's CHANGELOG.md section, checked before anything is created
        tmp = tempfile.NamedTemporaryFile("w", suffix=".md", delete=False, encoding="utf-8")
        with tmp:
            tmp.write(changelog_notes(a.tag, repo))
        notes = tmp.name
    if not legacy:
        with open(notes, encoding="utf-8") as f:
            if NO_AUTO_UPDATE_COMMENT not in f.read():
                die("SBO_UPDATE_LEGACY_ED25519 is OFF: the release text must carry %s (updater_release.py notes adds it)"
                    % NO_AUTO_UPDATE_COMMENT)    # a draft first (invisible to players and to releases/latest), every asset uploaded and checked, then published
    # in one step: a release is never visible without its assets
    cmd = ["gh", "release", "create", a.tag, "--repo", repo, "--draft", "--title", a.title or m["version"],
           "--notes-file", notes] + (["--prerelease"] if a.prerelease else []) + files
    print("gh release create %s --repo %s --draft (%s)" % (a.tag, repo, ", ".join(names)))
    rc = subprocess.run(cmd).returncode
    if notes != a.notes:
        os.unlink(notes)
    if rc != 0:
        die("gh release create failed; the draft (if any) stays unpublished")
    r = subprocess.run(["gh", "release", "view", a.tag, "--repo", repo, "--json", "assets"], capture_output=True, text=True)
    if r.returncode != 0:
        die("gh release view failed; the draft stays unpublished")
    up = {x["name"]: x["size"] for x in json.loads(r.stdout)["assets"] if x.get("state", "uploaded") == "uploaded"}
    for f in files:
        if up.get(os.path.basename(f)) != os.path.getsize(f):
            die("asset %s missing or of another size on the draft; the draft stays unpublished" % os.path.basename(f))
    pub = ["gh", "release", "edit", a.tag, "--repo", repo, "--draft=false"] + (
        ["--prerelease", "--latest=false"] if a.prerelease else ["--latest"])
    print("publishing %s (%d assets checked)%s" % (a.tag, len(files), "" if a.prerelease else ", marked Latest"))
    sys.exit(subprocess.run(pub).returncode)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("installed"); s.add_argument("dir"); s.add_argument("--version", required=True)
    s.add_argument("--commit"); s.add_argument("-o", "--out", required=True); s.set_defaults(fn=cmd_installed)
    s = sub.add_parser("manifest"); s.add_argument("zip"); s.add_argument("--version", required=True)
    s.add_argument("--commit"); s.add_argument("--remove"); s.add_argument("--previous", action="append")
    s.add_argument("-o", "--out", required=True)
    s.set_defaults(fn=cmd_manifest)
    for name, fn in (("sign", cmd_sign), ("pubkey", cmd_pubkey)):
        s = sub.add_parser(name)
        if name == "sign":
            s.add_argument("manifest"); s.add_argument("-o", "--out")
        s.add_argument("--slhdsa", action="store_true", help="SLH-DSA-SHA2-256s (default: Ed25519)")
        g = s.add_mutually_exclusive_group(required=True)
        g.add_argument("--key"); g.add_argument("--key-env")
        s.set_defaults(fn=fn)
    s = sub.add_parser("verify"); s.add_argument("manifest"); s.add_argument("sig"); s.add_argument("--pubkey")
    s.add_argument("--slhdsa", action="store_true", help="SLH-DSA-SHA2-256s (default: Ed25519)")
    s.set_defaults(fn=cmd_verify)
    s = sub.add_parser("zip"); s.add_argument("folder"); s.add_argument("-o", "--out", required=True); s.set_defaults(fn=cmd_zip)
    s = sub.add_parser("publish"); s.add_argument("tag"); s.add_argument("dir")
    s.add_argument("--notes", help="release text file (default: the tag's section of CHANGELOG.md)")
    s.add_argument("--prerelease", action="store_true"); s.add_argument("--title"); s.add_argument("--repo")
    s.set_defaults(fn=cmd_publish)
    s = sub.add_parser("notes"); s.add_argument("version"); s.add_argument("--no-link", action="store_true")
    s.add_argument("--repo"); s.set_defaults(fn=cmd_notes)
    s = sub.add_parser("check-changelog"); s.set_defaults(fn=cmd_check_changelog)
    a = p.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
