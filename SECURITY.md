# Security Policy

TimeTrace is an experimental local application with no sync API or telemetry. Do not expose its logs as a network service. Use synthetic examples and remove app names, device identifiers and personal paths from reports. Never attach real usage logs or signing keys to a public issue.

Use a private reporting channel to reach the maintainers about sensitive issues. CI builds are for testing. Check the commit and the source branch before running a build. Android debug signatures are not release signatures and Windows development binaries are unsigned.
