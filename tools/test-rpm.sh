#!/usr/bin/env bash
# Test end-to-end con una fixture di Apache Tika. Avvia un container pulito per esecuzione.
set -euo pipefail
version=$(cat VERSION)
rpm="$PWD/dist/v$version/mailarchiver-light-$version-1.x86_64.rpm"
test -f "$rpm"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if [ -n "${2:-}" ]; then
    cp "$2" "$tmp/sample.pst"
else
    curl -fsSL https://raw.githubusercontent.com/apache/tika/main/tika-parsers/tika-parsers-standard/tika-parser-microsoft-module/src/test/resources/test-documents/testPST.pst -o "$tmp/sample.pst"
fi
echo "f2a6b1d2cad00f574e3d1c1211c4b1c854d6526caea77213adc3da92b7813ae3  $tmp/sample.pst" | sha256sum -c -
chmod 644 "$tmp/sample.pst"
container=$(docker run --rm -d -v "$rpm:/tmp/test.rpm:ro" -v "$tmp/sample.pst:/tmp/sample.pst:ro" "${1:?Indica immagine Docker}" sleep 900)
trap 'docker stop -t 1 "$container" >/dev/null; rm -rf "$tmp"' EXIT
docker exec "$container" bash -ec '
head -2 /etc/os-release
dnf -y install /tmp/test.rpm
rpm -V mailarchiver-light
if rpm -q libpst; then exit 1; fi
grep -Fx Terminal=true /usr/share/applications/mailarchiver-light.desktop
for tool in tesseract gs pdftotext pdftoppm xdg-open; do command -v "$tool"; done
tesseract --list-langs
for exe in /usr/bin/mailarchiver-light /usr/libexec/mailarchiver-light/readpst; do
    test -x "$exe"
    ldd "$exe" >/tmp/ldd.log 2>&1
    if grep -E "not found|no version information|libpst[.]so" /tmp/ldd.log; then exit 1; fi
done'
docker exec -i -u 1001:1001 "$container" bash -se <<'TEST'
export HOME=/tmp/user XDG_DATA_HOME=/tmp/user/data
mkdir -p "$XDG_DATA_HOME/mailarchiver-light/importa"
cp /tmp/sample.pst "$XDG_DATA_HOME/mailarchiver-light/importa/"
mailarchiver-light --no-browser >/tmp/start.log 2>&1 &
pid=$!
trap 'kill "$pid" || true; cat /tmp/start.log' EXIT
sleep 1
api=http://127.0.0.1:8765/api
curl --retry 30 --retry-connrefused --retry-delay 1 -fsS http://127.0.0.1:8765/ | grep -o '<title>.*</title>'
if grep -F 'no version information' /tmp/start.log; then exit 1; fi
grep -F 'readpst: /usr/libexec/mailarchiver-light/readpst' /tmp/start.log
curl -fsS -H 'Content-Type: application/json' -d '{"root":"i","path":"sample.pst"}' "$api/import/path" | grep '"job_id":1'
for i in {1..90}; do
    job=$(curl -fsS "$api/jobs/1")
    if grep -q '"status":"done"' <<<"$job"; then break; fi
    if grep -q '"status":"error"' <<<"$job"; then echo "$job"; exit 1; fi
    sleep 1
done
grep -o '"status":"done"' <<<"$job"
curl -fsS -H 'Content-Type: application/json' -d '{}' "$api/search" | grep -oE '"total":[1-9][0-9]*'
curl -fsS "$api/emails/1/eml" -o /tmp/export.eml
test -s /tmp/export.eml
echo "Importazione PST ed esportazione EML OK"
TEST
