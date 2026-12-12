# Security and privacy

## Reporting vulnerabilities

Use GitHub's [private vulnerability reporting](https://github.com/weegulus/ballpaper/security/advisories/new)
for suspected security problems. Include the affected commit, reproduction steps,
impact and a minimal sample where useful. Do not post credentials or private
wallpaper files. The [repository security policy](../SECURITY.md) defines support.

## Local application boundaries

Ballpaper runs as your desktop user. It is not a sandbox for hostile media.
Images are decoded by native libraries; videos run through mpvpaper/libmpv and
FFmpeg. Helpers inherit your user's access. Keep Ballpaper and those dependencies
updated, and use media you trust.

The control interface uses a Unix socket restricted to the current user, with
bounded messages and client timeouts. State and preferences use private files.
Those measures do not protect data from another process already running as you.

## Network access

Local image browsing needs no online account. Wallhaven searches and collection
browsing perform HTTPS API and thumbnail requests; downloading a wallpaper fetches
the original into your chosen library's `Wallhaven/` directory. A `.source.json`
file records its source links. Remote artwork retains its original rights.
Opening a source link uses your system browser.

Wallhaven API keys are stored through libsecret in the desktop's Secret Service
keyring, never in settings, source metadata, URLs or command arguments. Requests
send the key in `X-API-Key` to the fixed `https://wallhaven.cc/api/v1/` origin;
authenticated redirects are rejected. The account form masks entered keys.
Disconnect removes the stored key. Connecting requires an available, unlocked
Secret Service keyring; there is no plaintext fallback. The account's username,
filters and saved searches use `~/.config/ballpaper/wallhaven.toml`.

Linked collection/search sources refresh hourly in the wallpaper service, with
a user-selected limit of 24–2400 cached wallpapers per source. API requests are
throttled across the app and service, with a cooldown after rate-limit responses.
Failed refreshes retain the last available wallpapers. Unlinking a source removes
its bucket membership without deleting downloaded files or changing Wallhaven.

The documentation site loads an analytics script from `stats.barrulus.com`,
configured for Ballpaper. That service receives analytics requests from your
browser. Search itself runs locally using a static index. Fonts and all other
site assets are served with the site. GitHub Pages may also process ordinary
hosting request logs under its own policies.

## Build and publication safeguards

Dependencies are pinned in `flake.lock`. GitHub Actions are pinned to commit SHAs;
Dependabot proposes updates for review. The Hugo download is checked against a
fixed SHA-256 before execution. CI scans Git history for secrets and runs package
tests. Publishing jobs run only for the canonical repository's main branch;
pull-request jobs do not receive the Cachix write token or Pages write permissions.

These controls reduce specific risks; they do not constitute an application
security audit. Nix input updates and vendored code still need maintainer review.
