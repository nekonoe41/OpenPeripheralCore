# Security policy

OpenPeripheralCore v0.1.0 is a Development Preview. There is no supported stable
release series yet. Security findings are reviewed against the current source;
fixes and affected versions are recorded in the changelog or release notes.

## Report a vulnerability

If GitHub private vulnerability reporting is available, use
[Report a vulnerability](https://github.com/nekonoe41/OpenPeripheralCore/security/advisories/new).
If it is unavailable, open an issue requesting a confidential contact channel
without including exploit details or sensitive material. A private-reporting
channel is not assumed to be enabled.

A useful report identifies the affected version, exact target/configuration,
minimal reproduction, impact, and whether the result is simulated, compiled,
or measured on hardware. Do not include credentials, unpublished third-party
code, confidential project files, or personal data in a public issue.

## Relevant boundaries

- Host tests and vendor builds do not qualify security-sensitive deployment,
  electrical safety, or real-time behavior. Physical results remain
  `HIL_NOT_RUN` unless a specific measurement record says otherwise.
- Port Extender framing CRCs detect corruption; they do not authenticate a
  host. Evaluation session tokens are not a security protocol.
- The offline assessor processes source as data. It does not upload the project
  or execute its build scripts. Treat untrusted input as untrusted data and
  review generated reports before sharing them.
- Source paths are included only by explicit detailed-report options. Generated
  evidence and reports still require review for sensitive content.

Public PR validation uses disposable hosted infrastructure and read-only
repository permissions. It must not expose credentials, hardware access, or a
privileged execution path to untrusted contribution code.
