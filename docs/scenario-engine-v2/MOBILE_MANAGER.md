# Standalone mobile manager

[Requirements](REQUIREMENTS.md) · [Access model](STORAGE.md)

R37 requires one local HTML file with embedded CSS and JavaScript. Target
Android Chrome and iOS Safari, touch first in both orientations. No app,
hosted page, controller assets, CDN, backend or internet dependency.
Use the device HTTP interface directly. This is a feasibility requirement,
not a claim that either platform supports local-file networking.

## Connection and catalogue

- R38: Find Me runs only on demand within a user-selected authorized local
  network. Configure the HTTP port (default 80) and identification endpoint.
  Verify compatible responses, not just open ports. Bound concurrency and
  time, show progress, allow cancellation and list multiple matches. Always
  support manual address entry. Discovery grants no management rights.
- R41: keep results in the current session only. Do not persist device IDs,
  addresses, names or credentials. Start each session with manual entry or
  on-demand discovery, without relying on browser storage.
- R39b/R40: distinguish same-name controllers by their stable IDs. Use the
  [capability report](ARCHITECTURE.md#controller-identity-and-capabilities-d28)
  to disable unsupported controls and check ranges and image compatibility.
  Neither identity nor advertised features grant permission.
- R42: retrieve the read-only installed-scenario list on connection, on
  request and after successful install, replacement or deletion. Highlight
  active playback, distinguish legacy read-only entries and show names,
  numbers and pixel counts without hardcoding. Select by current handle;
  refresh on stale references. Bound response memory and test the full
  catalogue. The [roadmap](../SCENARIO_ENGINE_V2_PLAN.md) lists candidate
  routes; pagination, schema and legacy references are not frozen.
- Expose playback, speed, brightness, effect parameters, placement preview,
  diagnostics, RAM preview and authorized management. Distinguish unsaved
  adjustments from explicit saves. Never treat discovery as authentication.

## Feasibility gate

The [feasibility review](MOBILE_FEASIBILITY.md) separates documented browser
behavior from untested phone workflows and compares fallback options.

Resolve CORS and preflight policy together with the
[D36–D42 feasibility checks](ACCESS.md#feasibility-and-verification-gates). Require
fresh authorization for each new session without relying on remembered tokens.
Specify how users supply credentials again when required. The
[current HTTP guard](../http-api.md) uses custom headers such as `X-Strip-Test`
to force a cross-origin preflight that the controller rejects. A local file
can present an opaque origin serialized as `null`. Even reading the catalogue
needs a permitted cross-origin response; guarded requests or an Authorization
header also require a successful OPTIONS preflight. Allowing `null` does not
identify this manager: unrelated files and sandboxed pages can share it.

Check Chrome's Local Network Access permission behavior for `file://` on
Android and the corresponding access restrictions in iOS Safari.
Record phone, OS, file-opening path and browser versions separately. Verify
actual JavaScript execution rather than a document preview, local network
permissions, cross-origin restrictions, manual connection, discovery, listing,
controls, file selection and upload. Repeat with browser storage disabled.
Manual entry does not bypass browser restrictions. Do not weaken write
authorization or trust arbitrary local-file origins. If blocked, bring
alternatives to the maintainer instead of silently requiring a hosted page.
No device access or testing is authorized by this plan.
