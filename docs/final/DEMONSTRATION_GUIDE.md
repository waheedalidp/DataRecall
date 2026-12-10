# Synthetic demonstration and physical test guide

## Five to ten minutes

The release fixture images are generated from the project's synthetic image generator. The launcher makes a separate synthetic workspace. Within that workspace, the dashboard config approves an input file and four scopes named archive, clean, visual, and unavailable-demo. The unavailable scope is intentionally missing.

| Time | Action | Evidence to show |
| --- | --- | --- |
| 0–1 min | Start the launcher in demo mode and open the printed loopback URL with its passcode. | Empty dashboard and explicit configured scopes. |
| 1–2 min | Register synthetic-photo on References with perceptual capture enabled. | One saved reference with SHA-256 and perceptual fingerprint. |
| 2–3 min | Run Ghost copies with archive and visual scopes under Exact + visual. | An exact renamed copy and possible resized and recompressed matches. Hamming distances appear as distances. |
| 3–4 min | Verify archive, clean, and unavailable-demo using Exact only. | Remaining, verified absent, and unknown evidence. |
| 4–6 min | Move **only** the synthetic archive/renamed-copy.png to a temporary location outside any configured scope. Verify archive alone. Return the same synthetic file to archive and verify again. | One verified absence followed by confirmed reappearance. The verification app itself does not move the file. |
| 6–7 min | Open Resurrection and Data lineage. Inspect the reappearance interval and a matching-location node. | Baseline observation, later observation, and undirected evidence edges. |
| 7–8 min | Open Reports. Print or save PDF and download JSON. | Report with run ID, observation time, policy, scopes, matches and coverage gaps. |
| 8–9 min | Stop the server and restart with the same synthetic configuration. | Saved reference, verification and event evidence remains available. |
| 9–10 min | Use the enrolled agent for a health check and remote verification. | Actual mutual TLS connection alongside independent verification state. |

Only move the named fixture inside the dedicated demo parent. Use a sibling holding location outside archive, clean, visual and unavailable-demo. The automated package test creates and removes only its own generated sandbox. Hosted CI captures screenshots from the Playwright synthetic test at desktop and mobile widths.

## Authenticated loopback test

The Phase 8 CTest suite starts real agent and coordinator processes with generated short-lived certificates. The dashboard REST suite also initiates real scoped agent verification and reloads its reports. For a manual setup, follow the [networking guide](../DISTRIBUTED_NETWORKING.md) using the agent and coordinator examples. Use a private test CA, two distinct leaf certs with the appropriate client or server usage, subject alternative name IP 127.0.0.1 for the agent, and verified SHA-256 leaf pins. Initialize an agent replay database in a separate private directory. Give the agent a fresh synthetic scope and start it on loopback. Point the dashboard configuration's coordinator path at the private coordinator config, restart the dashboard, then use Storage agents and Verification. If connection health fails, inspect the expected port, CA trust, leaf expiry, pin, and clock.

## Owner's Windows laptop and authorized Linux VM

1. Download each platform's private artifact, verify the SHA-256, and extract it. Use the [user guide](USER_GUIDE.md) for commands and runtime requirements. Record Windows version, Linux kernel, package checksum and exact application version in a private team note.
2. Run the local synthetic demonstration on both systems. Record whether the launcher opens, reference capture works, and the three verification states match the actual fixtures.
3. On a VM that you administer, create a private agent config with a dedicated synthetic scope and distinct leaf certificate. Start the Linux agent and confirm its local enrollment. Use a Windows coordinator/dash configuration with the registered ID, cert pin and scope. Keep the agent loopback-only.
4. With explicit VM authorization and an independently verified SSH host key, use the OS's approved SSH client in forwarding-only mode to connect the Windows loopback port to the VM loopback agent port. Use an isolated private network and an existing authorized VM account.

```sh
ssh -N -L 127.0.0.1:8443:127.0.0.1:8443 VM_ACCOUNT
```

5. Use the forwarded loopback port in the coordinator config and check real mutual TLS health. Verify the synthetic scope, add a synthetic copy on the VM, and verify again. Stop the VM agent and check that the scope goes unknown. Keep certificates and evidence private.
6. Stop the dashboard, agent, and forwarding connection with Ctrl+C. Record any incompatible runtime, certificate or clock issue. Share only redacted synthetic results.

The hosted Windows runner, a hosted Linux job, and multiple loopback processes are separate from this physical Windows 10 and cross-device VM exercise.
