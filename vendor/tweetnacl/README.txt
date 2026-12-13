TweetNaCl 20140427, public domain (https://tweetnacl.cr.yp.to/software.html):
tweetnacl.c and tweetnacl.h from https://tweetnacl.cr.yp.to/20140427/, unmodified (their SHA-256
is pinned in CMakeLists.txt). Hermit uses only its Ed25519 signature check (crypto_sign_open) to
verify the signature of a release's SHA256SUMS file before an update installs; the tests also use
crypto_sign_keypair and crypto_sign with a throwaway key.
