# Security

Report vulnerabilities privately to the maintainers using the repository's private vulnerability reporting channel when available. Describe the affected revision and a minimal reproduction with synthetic data. Keep sensitive details out of public issues.

- Keep voice provider credentials on the server. Use trusted HTTPS and WSS endpoints with matching hosts and ports.
- Never commit network credentials, tokens, private keys, device identities, flash reads, NVS data or private certificates. Sanitize diagnostic logs and screenshots.
- The setup portal is available over the board's temporary password-protected Wi-Fi network. Enter credentials only on the network and page shown by your own device.
- The profile and connection ticket share the device's NVS partition. Anyone with physical flash access may be able to read them. Revoke a lost device in the dashboard and rotate exposed credentials.
- Consult [installation and recovery](docs/FLASHING.md) before any hardware test. A successful build alone cannot establish that an existing board is compatible.
