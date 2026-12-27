#!/bin/bash
# Gets the newest pages, examples and LispBM reference into documentation/, and the glossary and FAQ of vesclabs.com into
# res/knowledge_base/, and makes res_documentation.qrc. When that file exists qmake builds all of it into VESC Tool. None of
# them are in git. The version.txt in both folders says how new they are. Needs curl, tar and python3.
#
# update_documentation.sh             from https://github.com/vedderb/vesc_documentation
# update_documentation.sh <folder>    from a copy of that repository on this computer, with what is committed there
#
# There is a folder for each version of VESC Tool and the firmware, and VESC Tool uses the one for VT_VERSION in vesc_tool.pro.
# Changes belong in that repository and not in documentation/, which this replaces.
set -e
cd "$(dirname "$0")"
repo=https://github.com/vedderb/vesc_documentation
branch=main
version=$(sed -n 's/^VT_VERSION *= *\([0-9.]*\).*/\1/p' vesc_tool.pro)
tmp=.documentation_tmp
rm -rf $tmp
trap 'rm -rf $tmp' EXIT

# Changes that were made in the copy, and not in the repository, would be lost
sums() {
    (cd documentation && find . -type f ! -name .sums ! -path '*/__pycache__/*' | LC_ALL=C sort | while read -r f; do cksum "$f"; done)
}
if [ -f documentation/.sums ] && ! sums | diff documentation/.sums - > /dev/null; then
    echo "These files were changed in documentation/. Move the changes to the repository of the documentation, and remove documentation/:"
    sums | diff documentation/.sums - | sed -n 's/^[<>] [0-9]* [0-9]* /  /p' | sort -u
    exit 1
fi

mkdir -p $tmp/new
if [ -n "$1" ]; then
    git -C "$1" archive --prefix=x/ --format=tar.gz $branch > $tmp/get.tar.gz || true
else
    curl -fsSL "$repo/archive/refs/heads/$branch.tar.gz" > $tmp/get.tar.gz || true
fi
tar -xz --strip-components=1 -C $tmp/new -f $tmp/get.tar.gz || { echo "Could not get the documentation from ${1:-$repo}"; exit 1; }
grep -q '^commit [0-9a-f]\{40\}' $tmp/new/version.txt || { echo "version.txt of the documentation has no commit"; exit 1; }

# The glossary and FAQ in the form that widgets/knowledgebase.cpp downloads them
python3 - $tmp/kb <<'EOF'
import datetime, hashlib, json, os, re, sys, urllib.request

def get(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "VESC Tool"}), timeout=60)

out, data, files = sys.argv[1], {}, ["data.json", "version.txt"]
os.makedirs(out + "/img")
for kind in ("glossary_term", "vesc_faq"):
    data[kind], page, pages = [], 1, 1
    while page <= pages:
        with get("https://www.vesclabs.com/wp-json/wp/v2/%s?per_page=100&page=%d&_fields=link,title,content" % (kind, page)) as r:
            data[kind] += json.load(r)
            pages, page = int(r.headers["X-WP-TotalPages"]), page + 1
    assert data[kind], kind + " is empty"
html = "".join(e["content"]["rendered"] for e in data["vesc_faq"] + data["glossary_term"])
for url in sorted(set(re.findall(r'<img\b[^>]*?\bsrc="(https?://[^"]+)"', html))):
    name = "img/%s%s" % (hashlib.sha1(url.encode()).hexdigest(), os.path.splitext(url)[1])
    with get(url) as r, open(out + "/" + name, "wb") as f:
        f.write(r.read())
    files.append(name)
with open(out + "/data.json", "w", encoding="utf-8") as f:
    json.dump(data, f, ensure_ascii=False, indent=1, sort_keys=True)
with open(out + "/version.txt", "w") as f:
    f.write("date %s\n" % datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"))
with open(out + "/knowledge_base.qrc", "w") as f:
    f.write('<RCC>\n    <qresource prefix="/knowledge_base">\n%s    </qresource>\n</RCC>\n' %
            "".join("        <file>%s</file>\n" % n for n in files))
print("res/knowledge_base/ has %s and %d pictures" % (" and ".join("%d of %s" % (len(v), k) for k, v in data.items()), len(files) - 2))
EOF

rm -rf documentation res/knowledge_base
mv $tmp/new documentation
mv $tmp/kb res/knowledge_base
sums > $tmp/sums && mv $tmp/sums documentation/.sums

# Without the scripts of the repository
{
    printf '<RCC>\n    <qresource prefix="/">\n        <file>documentation/version.txt</file>\n'
    find documentation/[0-9]* -type f ! -name '*.py' ! -name '*.sh' | LC_ALL=C sort | sed 's|.*|        <file>&</file>|'
    printf '    </qresource>\n</RCC>\n'
} > res_documentation.qrc

echo "documentation/ has $(cd documentation && echo [0-9]*):"
cat documentation/version.txt
[ -d "documentation/$version" ] || echo "There is no folder for $version yet, so VESC Tool uses the one before it."
