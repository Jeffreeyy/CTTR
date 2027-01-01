# Reporting a security issue

Please [submit a private security report](https://github.com/Jeffreeyy/CTTR/security/advisories/new) for suspected security issues with the launcher, player, update service or lobby. Include the affected version, platform, impact and the shortest steps needed to reproduce the issue locally. Leave out passwords, signing keys, tokens, room codes, personal paths, game data and saves. If a credential was exposed, revoke it at its provider immediately.

Use [Issues](https://github.com/Jeffreeyy/CTTR/issues) for ordinary bugs and feature requests.

## Trusted downloads

Start at the [official download page](https://jeffreeyy.github.io/CTTR/) or the [launcher release](https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel). Public downloads require no account or access token.

The launcher verifies the signature on the update list and checks the size and SHA-256 digest of each launcher and player package. Launcher installers also carry an update signature bound to their version. If verification fails, stop and report the version and filename. Do not bypass the check.

The [verification key](launcher/src-tauri/tauri.conf.json) and default lobby address are public by design. The private key belongs outside the repository. Only the release signing step needs it. See [release instructions](launcher/README.md) for key handling and verification tests.
