#!/bin/bash
# Makes a certificate of your own for building Freelight on this Mac. Run it once.
#
# macOS ties Input Monitoring, Accessibility and Screen Recording to the signature of an app. Signed "ad
# hoc", every build is another app, and all of them have to be given again. Signed with the same
# certificate, macOS knows the next build again. It is self-made: other Macs still warn about the app.
#
# The key never leaves this folder and never belongs in the repository. Whoever has it can make a program
# that macOS takes for your Freelight. It has a keychain of its own; yours is not touched.
# To undo: delete the folder. The next build is signed ad hoc again.
set -euo pipefail
DIR="$HOME/.freelight-signing"
[ ! -e "$DIR" ] || { echo "$DIR is there already"; exit 0; }
umask 077
mkdir "$DIR"
trap 'security delete-keychain "$DIR/signing.keychain-db" 2>/dev/null || true; rm -rf "$DIR"' EXIT  # all or nothing
cd "$DIR"
/usr/bin/openssl rand -hex 24 > password
PASSWORD=$(cat password)
cat > config <<C
[req]
distinguished_name = name
x509_extensions = use
prompt = no
[name]
CN = Freelight local build
[use]
basicConstraints = critical,CA:false
keyUsage = critical,digitalSignature
extendedKeyUsage = critical,codeSigning
C
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 7300 -config config -keyout key.pem -out certificate.pem 2>/dev/null
/usr/bin/openssl pkcs12 -export -inkey key.pem -in certificate.pem -passout file:password -out key.p12
security create-keychain -p "$PASSWORD" "$DIR/signing.keychain-db"
security set-keychain-settings "$DIR/signing.keychain-db"  # does not lock itself after a while
security import key.p12 -k "$DIR/signing.keychain-db" -P "$PASSWORD" -T /usr/bin/codesign >/dev/null
security set-key-partition-list -S apple-tool:,apple: -s -k "$PASSWORD" "$DIR/signing.keychain-db" >/dev/null 2>&1
rm -f key.pem key.p12 config  # the keychain has the key now
trap - EXIT
echo "made $DIR; mac/bauen.sh uses it from now on"
