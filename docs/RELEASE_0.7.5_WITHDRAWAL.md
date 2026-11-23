# Withdrawal of experimental 0.7.5 from installation feeds

On 18 November 2026, at the owner's request, the live Base and shared extensions.xml feeds, public Base config.json, and bootstrap server config.json were changed to offer stable Standalone Base 0.7.3 for Baby and Fab4. XML SHA-1 sidecars were regenerated. The bootstrap container was restarted and its mounted config verified. There is no config.xml in the inventoried deployment locations.

The original 0.7.3 package bytes were not replaced. Both public ZIPs passed ZIP integrity, SHA-1, and SHA-256 checks against packaging/releases/0.7.3.json:

| Target | ZIP | Installer SHA-1 |
| --- | --- | --- |
| Baby | http://49.12.198.91/sbstandalonebase/StandaloneBase-0.7.3-baby.zip | e13eaa1cdac01a9cf8b4318f2fd466a5af13a7cc |
| Fab4 | http://49.12.198.91/sbstandalonebase/StandaloneBase-0.7.3-fab4.zip | db8651d0f7d022cabb9d03621b8c80eb00aa0f7c |

Unrelated applet entries were preserved, including Spotify, Qobuz, and Radio. The Radio-only feed was inventoried and did not need changes. Public feed bytes and SHA-1 sidecars were checked. Six live jiveapplets requests (Baby/Fab4 with firmware 7.7.2, 7.7.3, and 9.0.2) each returned Base 0.7.3 with the stable ZIP URL. A guessed IP-based /squeezebox/extensions.xml alias returned 404; the actual shared feed at www.bytestack.nl/squeezebox/extensions.xml was verified.

Server backups are retained under /var/backups/standalonebase/withdraw-0.7.5-20261118-205628. Private snapshots, preconditions, publication receipt, and verification evidence are in ignored .local/rollback075/.

This withdraws 0.7.5 from the live installation catalogs. Historical experimental ZIPs and release manifests remain available by direct URL; installed devices are not automatically downgraded. This change does not clear occupied rollback slots on devices already running the experimental installer. Repository source remains the experimental development version; local development catalogs must not be treated as approval to republish 0.7.5.
