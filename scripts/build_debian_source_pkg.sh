#!/bin/bash
set -euo pipefail

# ==============================================================================
# Sen Việt (VieLotusIM) — Standard 3.0 (quilt) Debian Source Package Builder
# Generates offline-buildable Debian source package artifacts in dist/debian-src/:
#   - vielotus_${VERSION}.orig.tar.gz   (aligned with debian/watch GitHub tag)
#   - vielotus_${VERSION}-${DEB_REV}.debian.tar.xz
#   - vielotus_${VERSION}-${DEB_REV}.dsc
#   - vielotus_${VERSION}-${DEB_REV}_source.changes
# Ready for:
#   - Clean chroot builds (`sbuild -d unstable dist/debian-src/vielotus_*.dsc`)
#   - Debian Mentors / RFS (`dput mentors dist/debian-src/vielotus_${VERSION}-${DEB_REV}_source.changes`)
#   - Launchpad PPA upload (`dput ppa:<user>/vielotus ...`)
# ==============================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

if [ -z "${PUBLIC_REPO_DIR:-}" ]; then
    PUBLIC_REPO_DIR="${ROOT_DIR}"
fi

DEB_SRC_DIR="${PUBLIC_REPO_DIR}/CrossPlatform/packaging/debian"
if [ ! -d "${DEB_SRC_DIR}" ]; then
    DEB_SRC_DIR="${ROOT_DIR}/CrossPlatform/packaging/debian"
fi

# Default VERSION and DEB_REV from the topmost stanza of debian/changelog
CL_TOP_VER="$(head -n 1 "${DEB_SRC_DIR}/changelog" 2>/dev/null | sed -E 's/^vielotus \(([^)]+)\).*/\1/' || true)"
DEFAULT_VER="${CL_TOP_VER%-*}"
DEFAULT_REV="${CL_TOP_VER##*-}"
[ -z "${DEFAULT_VER}" ] && DEFAULT_VER="2.1.6+dfsg"
[ -z "${DEFAULT_REV}" ] || [ "${DEFAULT_REV}" = "${CL_TOP_VER}" ] && DEFAULT_REV="1"

VERSION="${1:-${DEFAULT_VER}}"
DEB_REV="${2:-${DEFAULT_REV}}"
UPSTREAM_VERSION="${VERSION%%+dfsg*}"
OUT_DIR="${ROOT_DIR}/dist/debian-src"

rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}"

ORIG_NAME="vielotus_${VERSION}.orig.tar.gz"
ORIG_PATH="${OUT_DIR}/${ORIG_NAME}"
RAW_ORIG_PATH="${OUT_DIR}/.raw_upstream_${UPSTREAM_VERSION}.tar.gz"
GITHUB_TAR_URL="https://github.com/stevedat/VieLotus-IM/archive/refs/tags/v${UPSTREAM_VERSION}.tar.gz"

if [ "${ALLOW_UNRELEASED_LOCAL_ARCHIVE:-0}" = "1" ]; then
    SKIP_GPG_SIGN=1
    export SKIP_GPG_SIGN
    if command -v git >/dev/null 2>&1 && git -C "${PUBLIC_REPO_DIR}" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        git -C "${PUBLIC_REPO_DIR}" archive --format=tar.gz --prefix="VieLotus-IM-${UPSTREAM_VERSION}/" HEAD > "${RAW_ORIG_PATH}"
    else
        python3 - "${PUBLIC_REPO_DIR}" "${RAW_ORIG_PATH}" "${UPSTREAM_VERSION}" <<'TAREOF'
import os, stat, sys, tarfile

src_dir, orig_path, version = sys.argv[1], sys.argv[2], sys.argv[3]
prefix = f"VieLotus-IM-{version}"
skip_top = {".git", ".build", "dist"}
mtime = 1763102100

with tarfile.open(orig_path, "w:gz") as tf:
    for dp, dns, fns in os.walk(src_dir):
        rel_dp = os.path.relpath(dp, src_dir)
        top_part = rel_dp.split(os.sep)[0] if rel_dp != "." else ""
        if top_part in skip_top:
            dns[:] = []
            continue
        dns[:] = sorted(d for d in dns if d not in (".git", ".build", "dist", "__pycache__", "build"))
        for fn in sorted(fns):
            if fn == ".DS_Store" or fn.startswith("._"):
                continue
            fp = os.path.join(dp, fn)
            rel_fp = os.path.relpath(fp, src_dir).replace(os.sep, "/")
            ti = tf.gettarinfo(fp, arcname=f"{prefix}/{rel_fp}")
            st = os.lstat(fp)
            if not ti.issym():
                ti.mode = 0o755 if (st.st_mode & stat.S_IXUSR) else 0o644
            ti.uid = 0
            ti.gid = 0
            ti.uname = "root"
            ti.gname = "root"
            ti.mtime = mtime
            if ti.issym():
                tf.addfile(ti)
            else:
                with open(fp, "rb") as f:
                    tf.addfile(ti, fileobj=f)
TAREOF
    fi
    echo "⚠ DRY-RUN CHƯA CÓ TAG (ALLOW_UNRELEASED_LOCAL_ARCHIVE=1): Đã dựng nguồn thô từ HEAD cục bộ và tắt ký GPG. TUYỆT ĐỐI KHÔNG dùng bản dựng này để nộp Debian/Mentors."
elif [ "${USE_LOCAL_TAG_ARCHIVE:-0}" = "1" ]; then
    if ! git -C "${PUBLIC_REPO_DIR}" rev-parse -q --verify "refs/tags/v${UPSTREAM_VERSION}" >/dev/null 2>&1; then
        echo "❌ LỖI: Không tìm thấy git tag cục bộ refs/tags/v${UPSTREAM_VERSION}." >&2
        exit 1
    fi
    git -C "${PUBLIC_REPO_DIR}" archive --format=tar.gz --prefix="VieLotus-IM-${UPSTREAM_VERSION}/" "refs/tags/v${UPSTREAM_VERSION}" > "${RAW_ORIG_PATH}"
    echo "✓ Đã xuất upstream tarball từ git tag cục bộ refs/tags/v${UPSTREAM_VERSION}."
else
    if ! command -v curl >/dev/null 2>&1; then
        echo "❌ LỖI: Thiếu công cụ curl để tải upstream tarball chuẩn từ ${GITHUB_TAR_URL}." >&2
        exit 1
    fi
    if ! curl -fsSL --max-time 30 "${GITHUB_TAR_URL}" -o "${RAW_ORIG_PATH}" 2>/dev/null || ! gzip -t "${RAW_ORIG_PATH}" >/dev/null 2>&1; then
        rm -f "${RAW_ORIG_PATH}"
        echo "❌ LỖI: Chưa có tag chính thức v${UPSTREAM_VERSION} trên GitHub (${GITHUB_TAR_URL}). Không dựng gói nộp Debian từ HEAD. Để chạy thử cục bộ trước khi tạo tag (không ký GPG, không dùng để upload), đặt ALLOW_UNRELEASED_LOCAL_ARCHIVE=1." >&2
        exit 1
    fi
    echo "✓ Đã tải upstream tarball chuẩn uscan từ tag v${UPSTREAM_VERSION}."

    if command -v git >/dev/null 2>&1 && git -C "${PUBLIC_REPO_DIR}" rev-parse -q --verify "refs/tags/v${UPSTREAM_VERSION}" >/dev/null 2>&1; then
        python3 - "${RAW_ORIG_PATH}" "${PUBLIC_REPO_DIR}" "${UPSTREAM_VERSION}" <<'PARITY_PYEOF'
import hashlib, io, subprocess, sys, tarfile

orig_path, repo_dir, version = sys.argv[1], sys.argv[2], sys.argv[3]
prefix = f"VieLotus-IM-{version}/"

def snapshot_tar(tf):
    entries = {}
    for member in tf.getmembers():
        if member.name == "pax_global_header" or member.isdev() or member.isdir():
            continue
        if member.issym():
            entries[member.name] = ("symlink", member.linkname, "")
        elif member.isreg():
            f = tf.extractfile(member)
            data = f.read() if f is not None else b""
            entries[member.name] = ("file", "", hashlib.sha256(data).hexdigest())
    return entries

with tarfile.open(orig_path, "r:gz") as gh_tf:
    gh_entries = snapshot_tar(gh_tf)

git_tar = subprocess.check_output(
    ["git", "-C", repo_dir, "archive", "--format=tar", f"--prefix={prefix}", f"refs/tags/v{version}"]
)
with tarfile.open(fileobj=io.BytesIO(git_tar), mode="r:") as git_tf:
    git_entries = snapshot_tar(git_tf)

if gh_entries != git_entries:
    gh_keys, git_keys = set(gh_entries), set(git_entries)
    missing = sorted(git_keys - gh_keys)
    extra = sorted(gh_keys - git_keys)
    changed = sorted(k for k in (gh_keys & git_keys) if gh_entries[k] != git_entries[k])
    print("❌ LỖI: Tarball tải từ GitHub KHÔNG khớp từng tệp với git tag cục bộ refs/tags/v" + version, file=sys.stderr)
    if missing:
        print(f"  - Thiếu từ GitHub ({len(missing)}): {missing[:5]}", file=sys.stderr)
    if extra:
        print(f"  - Dư trên GitHub ({len(extra)}): {extra[:5]}", file=sys.stderr)
    if changed:
        print(f"  - Sai nội dung/SHA-256 ({len(changed)}): {changed[:5]}", file=sys.stderr)
    sys.exit(1)

print(f"✓ Đã đối chiếu SHA-256 khớp 100% ({len(gh_entries)} tệp/liên kết) giữa GitHub v{version}.tar.gz và refs/tags/v{version}.")
PARITY_PYEOF
    fi
fi

# Repack upstream tarball according to DEP-5 Files-Excluded in debian/copyright when present
python3 - "${DEB_SRC_DIR}/copyright" "${RAW_ORIG_PATH}" "${ORIG_PATH}" "${VERSION}" <<'REPACK_PYEOF'
import fnmatch, gzip, io, os, re, shutil, sys, tarfile

copyright_path, raw_path, orig_path, version = sys.argv[1:5]
cp_text = open(copyright_path, "r", encoding="utf-8").read()
header = cp_text.split("\n\n", 1)[0]
m = re.search(r"^Files-Excluded:\s*(.*?)(?=\n[^\s#:]+:|\Z)", header, re.M | re.S)
excluded_patterns = []
if m:
    for line in m.group(1).splitlines():
        for tok in line.strip().split():
            tok = tok.strip().lstrip("./")
            if tok:
                excluded_patterns.append(tok)

def is_excluded(rel_path):
    rel_clean = rel_path.lstrip("./")
    for pat in excluded_patterns:
        pat_clean = pat.rstrip("/")
        if rel_clean == pat_clean or rel_clean.startswith(pat_clean + "/"):
            return True
        if fnmatch.fnmatch(rel_clean, pat_clean) or fnmatch.fnmatch(os.path.basename(rel_clean), pat_clean):
            return True
    return False

if not excluded_patterns and "+dfsg" not in version:
    shutil.move(raw_path, orig_path)
    sys.exit(0)

if "+dfsg" in version and not excluded_patterns:
    raise SystemExit("❌ LỖI: Phiên bản chứa +dfsg nhưng debian/copyright không khai báo Files-Excluded.")

new_prefix = f"VieLotus-IM-{version}"
removed = []
kept = 0
mtime = 1763102100

tar_buf = io.BytesIO()
with tarfile.open(raw_path, "r:gz") as src_tf, tarfile.open(fileobj=tar_buf, mode="w", format=tarfile.GNU_FORMAT) as dst_tf:
    members = sorted(src_tf.getmembers(), key=lambda x: x.name)
    for member in members:
        if member.name == "pax_global_header":
            continue
        parts = member.name.split("/", 1)
        rel = parts[1] if len(parts) > 1 else ""
        if not rel:
            continue
        if is_excluded(rel):
            removed.append(rel)
            continue
        new_ti = tarfile.TarInfo(name=f"{new_prefix}/{rel}")
        new_ti.type = member.type
        new_ti.mode = member.mode
        new_ti.uid = 0
        new_ti.gid = 0
        new_ti.uname = "root"
        new_ti.gname = "root"
        new_ti.mtime = mtime
        if member.issym() or member.islnk():
            new_ti.linkname = member.linkname
            dst_tf.addfile(new_ti)
            kept += 1
        elif member.isdir():
            dst_tf.addfile(new_ti)
        elif member.isreg():
            f = src_tf.extractfile(member)
            data = f.read() if f is not None else b""
            new_ti.size = len(data)
            dst_tf.addfile(new_ti, fileobj=io.BytesIO(data))
            kept += 1

with open(orig_path, "wb") as out_f:
    with gzip.GzipFile(filename="", mode="wb", fileobj=out_f, compresslevel=9, mtime=mtime) as gz:
        gz.write(tar_buf.getvalue())

os.remove(raw_path)

# Mandatory post-repack audit: verify ZERO excluded files remain inside final .orig.tar.gz
with tarfile.open(orig_path, "r:gz") as verify_tf:
    leaked = []
    for member in verify_tf.getmembers():
        parts = member.name.split("/", 1)
        rel = parts[1] if len(parts) > 1 else ""
        if rel and is_excluded(rel):
            leaked.append(rel)
    if leaked:
        raise SystemExit(f"❌ LỖI: Phát hiện tệp Files-Excluded còn sót trong {orig_path}: {leaked}")

if not removed:
    raise SystemExit("❌ LỖI: Files-Excluded không khớp tệp nào trong upstream tarball.")

print(f"✓ Đã repack DFSG {os.path.basename(orig_path)} ({kept} mục giữ lại, đã loại {len(removed)} tệp):")
for item in sorted(removed):
    print(f"  - excluded: {item}")
REPACK_PYEOF

python3 - "${DEB_SRC_DIR}" "${OUT_DIR}" "${VERSION}" "${DEB_REV}" "${ORIG_NAME}" <<'PYEOF'
import hashlib, io, lzma, os, re, sys, tarfile

deb_src, out_dir, version, deb_rev, orig_name = sys.argv[1:6]
full_ver = f"{version}-{deb_rev}"
deb_name = f"vielotus_{full_ver}.debian.tar.xz"
dsc_name = f"vielotus_{full_ver}.dsc"
orig_path = os.path.join(out_dir, orig_name)
deb_path = os.path.join(out_dir, deb_name)
dsc_path = os.path.join(out_dir, dsc_name)

mtime = 1763102100

def norm_tarinfo(ti):
    ti.uid = 0
    ti.gid = 0
    ti.uname = "root"
    ti.gname = "root"
    ti.mtime = mtime
    return ti

# Build debian.tar.xz cleanly without macOS resource-fork files
deb_buf = io.BytesIO()
with tarfile.open(fileobj=deb_buf, mode="w", format=tarfile.GNU_FORMAT) as tf:
    for dp, dns, fns in os.walk(deb_src):
        dns[:] = sorted(d for d in dns if d != "__pycache__")
        fns = sorted(f for f in fns if f != ".DS_Store" and not f.startswith("._"))
        for fn in fns:
            fp = os.path.join(dp, fn)
            sub_rel = os.path.relpath(fp, deb_src).replace(os.sep, "/")
            arc = f"debian/{sub_rel}"
            ti = tf.gettarinfo(fp, arcname=arc)
            is_exec_test = sub_rel.startswith("tests/") and fn != "control"
            ti.mode = 0o755 if (fn == "rules" or fn.endswith((".postinst", ".postrm", ".preinst", ".prerm")) or is_exec_test) else 0o644
            with open(fp, "rb") as f:
                tf.addfile(norm_tarinfo(ti), fileobj=f)

deb_xz = lzma.compress(deb_buf.getvalue(), preset=6)
with open(deb_path, "wb") as f:
    f.write(deb_xz)

with open(orig_path, "rb") as f:
    orig_bytes = f.read()

def file_hashes(data):
    return (
        hashlib.md5(data).hexdigest(),
        hashlib.sha1(data).hexdigest(),
        hashlib.sha256(data).hexdigest(),
        len(data),
    )

o_md5, o_sha1, o_sha256, o_len = file_hashes(orig_bytes)
d_md5, d_sha1, d_sha256, d_len = file_hashes(deb_xz)

control_text = open(os.path.join(deb_src, "control"), "r", encoding="utf-8").read()
src_stanza = control_text.split("\n\n", 1)[0]

def parse_deb822_field(stanza, key):
    m = re.search(rf"^{re.escape(key)}:\s*(.*?)(?=\n[^\s#:]+:|\Z)", stanza, re.M | re.S)
    if not m:
        return ""
    lines = [ln.strip() for ln in m.group(1).splitlines() if ln.strip()]
    return " ".join(lines).replace(", ", ", ")

maintainer = parse_deb822_field(src_stanza, "Maintainer")
homepage = parse_deb822_field(src_stanza, "Homepage")
standards = parse_deb822_field(src_stanza, "Standards-Version")
vcs_browser = parse_deb822_field(src_stanza, "Vcs-Browser")
vcs_git = parse_deb822_field(src_stanza, "Vcs-Git")
build_deps = parse_deb822_field(src_stanza, "Build-Depends")
build_deps = ", ".join(p.strip() for p in build_deps.split(",") if p.strip())

default_section = parse_deb822_field(src_stanza, "Section") or "utils"
bin_stanzas = [s.strip() for s in re.split(r"\n\s*\n", control_text)[1:] if s.strip()]
binary_names = []
pkg_list_entries = []
for bst in bin_stanzas:
    bname = parse_deb822_field(bst, "Package")
    if not bname:
        continue
    bsec = parse_deb822_field(bst, "Section") or default_section
    barch = parse_deb822_field(bst, "Architecture") or "any"
    binary_names.append(bname)
    pkg_list_entries.append((bname, bsec, barch))

own_binaries = set(binary_names)
testsuite_lines = ""
tests_ctrl_path = os.path.join(deb_src, "tests", "control")
if os.path.isfile(tests_ctrl_path):
    tc_text = open(tests_ctrl_path, "r", encoding="utf-8").read()
    triggers = set()
    for dep_block in re.findall(r"^Depends:\s*(.*?)(?=\n[^\s#:]+:|\n\s*\n|\Z)", tc_text, re.M | re.S):
        for alt in re.split(r"[,|]", dep_block):
            tok = alt.strip().split()[0] if alt.strip() else ""
            if tok and not tok.startswith("@") and tok not in own_binaries:
                triggers.add(tok)
    testsuite_lines = "Testsuite: autopkgtest\n"
    if triggers:
        testsuite_lines += f"Testsuite-Triggers: {', '.join(sorted(triggers))}\n"

pkg_list_block = "\n".join(
    f" {name} deb {sec} optional arch={arch}"
    for name, sec, arch in sorted(pkg_list_entries, key=lambda x: x[0])
)

dsc_content = f"""Format: 3.0 (quilt)
Source: vielotus
Binary: {', '.join(binary_names)}
Architecture: any all
Version: {full_ver}
Maintainer: {maintainer}
Homepage: {homepage}
Standards-Version: {standards}
Vcs-Browser: {vcs_browser}
Vcs-Git: {vcs_git}
{testsuite_lines}Build-Depends: {build_deps}
Package-List:
{pkg_list_block}
Checksums-Sha1:
 {o_sha1} {o_len} {orig_name}
 {d_sha1} {d_len} {deb_name}
Checksums-Sha256:
 {o_sha256} {o_len} {orig_name}
 {d_sha256} {d_len} {deb_name}
Files:
 {o_md5} {o_len} {orig_name}
 {d_md5} {d_len} {deb_name}
"""

with open(dsc_path, "w", encoding="utf-8") as f:
    f.write(dsc_content)
PYEOF

GPG_KEY="${GPG_KEY:-9B5642F2EBA2A1EC}"
DSC_PATH="${OUT_DIR}/vielotus_${VERSION}-${DEB_REV}.dsc"
CHANGES_PATH="${OUT_DIR}/vielotus_${VERSION}-${DEB_REV}_source.changes"

if [ "${SKIP_GPG_SIGN:-0}" != "1" ] && command -v gpg >/dev/null 2>&1 && gpg --list-secret-keys "${GPG_KEY}" >/dev/null 2>&1; then
    gpg --batch --yes --default-key "${GPG_KEY}" --digest-algo SHA256 --clearsign "${DSC_PATH}"
    mv "${DSC_PATH}.asc" "${DSC_PATH}"
fi

python3 - "${DEB_SRC_DIR}" "${OUT_DIR}" "${VERSION}" "${DEB_REV}" "${ORIG_NAME}" <<'CHANGES_PYEOF'
import email.utils, hashlib, os, re, sys

deb_src, out_dir, version, deb_rev, orig_name = sys.argv[1:6]
full_ver = f"{version}-{deb_rev}"
deb_name = f"vielotus_{full_ver}.debian.tar.xz"
dsc_name = f"vielotus_{full_ver}.dsc"
changes_name = f"vielotus_{full_ver}_source.changes"

# Parse topmost stanza from debian/changelog dynamically
cl_text = open(os.path.join(deb_src, "changelog"), "r", encoding="utf-8").read()
stanza_match = re.match(
    r"^(\S+)\s+\(([^)]+)\)\s+([^;]+);\s+urgency=(\S+)\n(.*?)\n -- ([^<]+<[^>]+>)\s+([^\n]+)",
    cl_text,
    re.S,
)
if not stanza_match:
    raise SystemExit("Invalid debian/changelog format")
pkg_name, cl_ver, dist_name, urgency, body_raw, changed_by, _cl_date = stanza_match.groups()
if cl_ver != full_ver:
    print(f"⚠ Lưu ý: debian/changelog đang ở {cl_ver}, khác với tham số {full_ver}; _source.changes dùng {full_ver}.", file=sys.stderr)

closes_nums = []
for c in re.findall(r"Closes:\s*#(\d+)", body_raw, re.I):
    if c not in closes_nums:
        closes_nums.append(c)

changes_lines = [f" {pkg_name} ({full_ver}) {dist_name}; urgency={urgency}"]
for ln in body_raw.splitlines():
    if ln.strip() == "":
        changes_lines.append(" .")
    else:
        changes_lines.append(" " + ln)
changes_block = "\n".join(changes_lines)

def file_info(fname):
    p = os.path.join(out_dir, fname)
    with open(p, "rb") as f:
        data = f.read()
    return (
        hashlib.md5(data).hexdigest(),
        hashlib.sha1(data).hexdigest(),
        hashlib.sha256(data).hexdigest(),
        len(data),
        fname,
    )

files = [file_info(dsc_name), file_info(orig_name), file_info(deb_name)]
date_str = email.utils.formatdate(localtime=True)

sha1_lines = "\n".join(f" {s1} {sz} {fn}" for _, s1, _, sz, fn in files)
sha256_lines = "\n".join(f" {s256} {sz} {fn}" for _, _, s256, sz, fn in files)
files_lines = "\n".join(f" {md5} {sz} utils optional {fn}" for md5, _, _, sz, fn in files)
closes_line = f"Closes: {' '.join(closes_nums)}\n" if closes_nums else ""

ctrl_text = open(os.path.join(deb_src, "control"), "r", encoding="utf-8").read()
desc_entries = []
for bst in [s.strip() for s in re.split(r"\n\s*\n", ctrl_text)[1:] if s.strip()]:
    pm = re.search(r"^Package:\s*(\S+)", bst, re.M)
    dm = re.search(r"^Description:\s*([^\n]+)", bst, re.M)
    if pm and dm:
        desc_entries.append((pm.group(1), dm.group(1).strip()))
desc_block = "\n".join(f" {p} - {d}" for p, d in sorted(desc_entries, key=lambda x: x[0]))

changes_content = f"""Format: 1.8
Date: {date_str}
Source: {pkg_name}
Architecture: source
Version: {full_ver}
Distribution: {dist_name}
Urgency: {urgency}
Maintainer: {changed_by.strip()}
Changed-By: {changed_by.strip()}
Description:
{desc_block}
{closes_line}Changes:
{changes_block}
Checksums-Sha1:
{sha1_lines}
Checksums-Sha256:
{sha256_lines}
Files:
{files_lines}
"""

with open(os.path.join(out_dir, changes_name), "w", encoding="utf-8") as f:
    f.write(changes_content)
CHANGES_PYEOF

if [ "${SKIP_GPG_SIGN:-0}" != "1" ] && command -v gpg >/dev/null 2>&1 && gpg --list-secret-keys "${GPG_KEY}" >/dev/null 2>&1; then
    gpg --batch --yes --default-key "${GPG_KEY}" --digest-algo SHA256 --clearsign "${CHANGES_PATH}"
    mv "${CHANGES_PATH}.asc" "${CHANGES_PATH}"
    echo "✓ Đã ký số GPG (${GPG_KEY}) cho .dsc và _source.changes"
fi

# Verify every quilt patch in debian/patches/series applies cleanly with 0 fuzz onto the repacked .orig.tar.gz
if [ -f "${DEB_SRC_DIR}/patches/series" ] && command -v patch >/dev/null 2>&1; then
    QUILT_TMP="$(mktemp -d)"
    tar -xzf "${ORIG_PATH}" -C "${QUILT_TMP}"
    QUILT_SRC="${QUILT_TMP}/VieLotus-IM-${VERSION}"
    while IFS= read -r _p || [ -n "${_p}" ]; do
        _p="${_p%%#*}"
        _p="$(printf '%s' "${_p}" | xargs)"
        [ -z "${_p}" ] && continue
        if ! patch -d "${QUILT_SRC}" -p1 --fuzz=0 --batch < "${DEB_SRC_DIR}/patches/${_p}"; then
            rm -rf "${QUILT_TMP}"
            echo "❌ LỖI: Quilt patch ${_p} không áp dụng sạch lên ${ORIG_NAME}." >&2
            exit 1
        fi
    done < "${DEB_SRC_DIR}/patches/series"
    rm -rf "${QUILT_TMP}"
    echo "✓ Đã xác minh toàn bộ quilt patch trong debian/patches/series áp dụng sạch (--fuzz=0) lên ${ORIG_NAME}."
fi

echo "================================================================="
echo "📦 Đã tạo bộ gói nguồn Debian 3.0 (quilt) tại ${OUT_DIR}:"
ls -lh "${OUT_DIR}"
echo "================================================================="
