# Standalone mobile manager: feasibility review

[Issue #202](https://github.com/zoosmand/xmas-illumination/issues/202) · [Requirements](MOBILE_MANAGER.md) · [Management access](ACCESS.md)

**Desktop scope accepted.** The [offline experiment](#experiment-1-offline-phone-check)
was [checked in desktop Chromium](https://github.com/zoosmand/xmas-illumination/pull/203#issuecomment-8214147549).
Phone adjustments and Android/iOS trials are deferred. No network or controller
trial has run. [D40–D42](ACCESS.md#revision-of-d37) replace the original
HTTPS proposal with authenticated messages over HTTP. The browser must still
allow the connection and the client must verify the controller.

## What the sources establish

| Question | Documented behavior | Still to prove |
|---|---|---|
| Will a downloaded file run? | Apple's [Quick Look](https://developer.apple.com/documentation/quicklook/qlpreviewcontroller) is a preview facility. [File origins](https://developer.mozilla.org/en-US/docs/Web/Security/Defenses/Same-origin_policy#file_origins) are usually opaque and handling varies. | Record the actual opening path, application, URL scheme and JavaScript execution. A visible page is not evidence that Safari or Chrome ran the script. |
| Can Android Chrome contact the LAN? | Chrome's [Local Network Access announcement](https://developer.chrome.com/blog/local-network-access) describes a secure-context permission and the replacement of the earlier Private Network Access experiment. The [adoption guide](https://docs.google.com/document/d/1QQkqehw8umtAgz5z0um7THx-aoU251p705FbIQjDuGs/edit) describes version-dependent coverage including Fetch. | Neither the public-site examples nor WebView behavior establish what happens for a local file in Chrome. Observe secure-context status, prompts and denial on the target version. |
| Does iOS grant a site LAN access? | Apple's [TN3179](https://developer.apple.com/documentation/technotes/tn3179-understanding-local-network-privacy) exempts Safari traffic from the OS local-network privacy check. | That exemption does not guarantee local-file execution, cross-origin access or permission to reach HTTP devices. Test Safari itself, not just Files preview. |
| Can the script read a response? | [Fetch](https://fetch.spec.whatwg.org/#http-cors-protocol) requires cross-origin sharing permission. An explicit Authorization header needs preflight and must be allowed by name. [MDN warns against allowing the null origin](https://developer.mozilla.org/en-US/docs/Web/HTTP/Reference/Headers/Access-Control-Allow-Origin#directives): unrelated sandboxed documents can present it too. | Check both OPTIONS and the actual response, including errors. A request visible at the server does not prove JavaScript received the result. |
| Can a browser reach the HTTP controller? | Chrome's Local Network Access rules and mixed-content restrictions depend on the requesting context and destination. | Test direct HTTP from the actual local file. A secure-context flag alone does not establish reachability. |

## Manual connection, then Find Me

1. **Start with a known test address.** Independently establish the expected
   controller identity during commissioning. An IP address, hostname or
   public ID is only a way to locate a candidate. Verify authenticated
   responses even after DHCP changes.
2. **Check the browser boundary before login.** A file cannot prove its
   identity through an opaque origin. Do not allowlist `null`, echo arbitrary
   origins, depend on ambient cookies or use an unreadable `no-cors` response.
   A LAN permission is not CORS, and preflight is not user authorization.
   If policy requires identifying the specific HTML file by Origin, this
   approach fails. Before testing protected requests, require review of a
   policy safe even when the caller's origin is untrusted. No such policy is
   approved here. Keep [existing HTTP guards](../http-api.md) unchanged.
3. **Use a trusted local copy of the manager.** Do not load scripts or an
   unsigned replacement client over HTTP. Keep credentials in memory only.
   Never send reusable secrets or follow a discovery redirect with credentials.
   Discard session state on disconnect or expiry. Load the catalogue only
   with Viewer access; require the [appropriate role](ACCESS.md#d36-one-authorization-decision-for-both-transports)
   for each control. Enforce access on the controller, not in the UI.
4. **Evaluate discovery separately.** Public identification supplies hints
   only. Verify the intended controller before management. If a browser
   blocks the required requests, report the gap rather than dropping Find Me.

## Alternatives if a gate fails

| Candidate | What it solves | Cost or remaining gate |
|---|---|---|
| A. Local file, authenticated messages over HTTP | Preserves R37, no hosted assets. | Requires real script execution, a safe cross-origin policy, device authentication and usable discovery on both targets. |
| B. Independently trusted hosted client | Can provide a stable client origin. | Changes R37. Still cross-origin and subject to browser restrictions on HTTP. Serving the manager over plain HTTP from the controller would allow script replacement. |
| C. Installed client | Can use platform networking and native discovery rather than browser file origins. | Changes R37. Adds distribution and platform maintenance. Still needs device trust, permissions, revocation and D42 message protection. |

If A fails, return the specific blocker for review before changing R37.
If discovery alone fails, review R38 separately. No alternative permits
unauthenticated management.

## Experiment 1: offline phone check

Transfer [mobile-check.html](../../tools/mobile-check.html) as a file, not a
link to a hosted copy. Save it locally on each phone. Disconnect from the
network, unlock rotation and open the saved file. Record whether it opens in
Chrome or Safari, another app or a preview. Do not change security settings.

1. If JavaScript stays at **Not detected**, capture the screen and stop.
   If the OS cannot open the file in the requested browser, record that too.
2. Tap **Light the strip** with a finger. Only the on-page illustration
   should change. A mouse click alone does not pass the touch check.
3. Confirm portrait, turn the phone sideways and confirm landscape. This
   checks two viewport shapes, not an orientation sensor.
4. Open the picker and cancel first. Then select the saved HTML file itself.
   The page checks for a selection and clears it without reading the file.
5. Expand **Test report**. Copy or screenshot it before closing or reloading.
   Include the phone, OS, browser version and opening steps. No result is saved
   by the page. A 4/4 result covers local interaction only; the reported window
   origin and secure-context flag do not establish CORS or LAN access.

## Evidence required before choosing a path

After separate authorization, start with an isolated test service and dummy
credentials, not the live controller. A fixture result covers only the client
path. Record each row separately for Android Chrome and iOS Safari as pass,
fail or not run. Include phone, OS, browser version, file source, opening
steps, trust setup and sanitized observations. Do not log secrets.

| Gate | Positive and negative evidence |
|---|---|
| R37 execution | Offline inline script responds to touch in both orientations; file selection works. Distinguish preview, script failure and network failure. Repeat without browser storage. |
| D42 messages | Verify the same device after a lease change. Reject an unexpected peer, altered reply, replay or redirect without exposing reusable credentials. |
| Browser policy | Record actual Origin, permission behavior, preflight and script-readable success and denial. Test an unrelated opaque-origin document without credentials. It must gain no private data or control. |
| R38 discovery (D28 identity) | On a separately approved isolated fixture network, verify bounded on-demand work, cancellation, duplicate names, incompatible responses and no matches. Verify manual entry independently. |
| R41, D36–D42 session | Restart with no remembered client state. Test denied roles, expiry and revocation without stale controls or automatic replay. |
| R42 catalogue | Verify authenticated refresh, legacy distinction, stale selection, pagination at 256 entries. |
| D41 upload | Verify authorized upload to the fixture only. |

**Independent RET6 gate:** the [ownership estimate](OWNERSHIP.md#cost-and-acceptance-gates)
leaves 26,624 B within the provisional SRAM target for **all** other work,
not just authentication. Measure linked Flash, static buffers, stack peaks,
message verification and concurrent upload and playback. Include watchdog and
DMA refill timing, bounded connection handling and no heap. A phone success
cannot qualify that budget. Follow the [security gates](ACCESS.md#feasibility-and-verification-gates)
before selecting libraries or enabling management.
