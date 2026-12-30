# Management access (D36–D42)

[Revision #204](https://github.com/zoosmand/xmas-illumination/issues/204) · [Issue #200](https://github.com/zoosmand/xmas-illumination/issues/200) · [D20 roles](STORAGE.md#compatibility-and-authority-d17-d20) · [Mobile feasibility](MOBILE_MANAGER.md#feasibility-gate)

The [approved decisions](DECISIONS.md#management-access) apply only to a future Engine 2.0 management
build. They do not enable management, change the existing HTTP or XMUP
contracts, select a security library or authorize provisioning.

## Starting point

The [HTTP build](../http-api.md) uses plaintext on an isolated LAN. Its
custom headers trigger browser preflight, not authentication. The
[XMUP backup token](../upload-protocol.md#update-session-binding) binds
a transfer, not a person. The [epoch seed](../upload-command.md#production-session-seed-policy)
is not cryptographic randomness. Neither an isolated LAN nor a serial cable
identifies the caller.

Assume a peer can observe, replay or alter unprotected traffic, impersonate
a discovered controller, or send commands concurrently on another transport.
Also consider a lost client, a revoked operator and an unrelated browser page.
Physical extraction of stored secrets requires a separate hardware review.
No readout protection changes are implied.

## D36: one authorization decision for both transports

Have each adapter supply an authenticated principal and session to one
manager. Derive roles on the device, never from a role asserted by a client.
Deny unclassified actions. Check build support, permission, current handle,
safety limits and resource availability independently. In particular, a
read-only build cannot acquire a writer through an administrator session.

| Minimum access | Allowed scope in a supporting build |
|---|---|
| Unauthenticated | Bounded liveness, public identification and the minimum discovery information needed to recognize a compatible controller. No names of shows, active handle, diagnostics or management. |
| Viewer | Full capabilities, catalogue, inspection and read-only playback status. |
| Operator | Viewer plus play, pause, stop, navigation, live show adjustments within established limits and validated RAM preview. |
| Administrator | Operator plus install, promote, replace, delete, rename, save, set boot and change installation settings, including unsaved safety changes. |
| No management role | Raw memory access, repair, chip erase, protection changes or bypassing the limiter. |

Keep automatic safety shutdown independent of any client session. Separate
credential administration from routine show management. An operator can
discard their preview but cannot promote it. An administrator cannot force
a stale handle, exceed the qualified electrical envelope or turn an ordinary
command into a maintenance operation. Keep old controls disabled by default
([D30](COMPATIBILITY.md#d30-legacy-compatibility)).

Report the same public identity on both transports. Use the D28 public ID,
not the raw UID, MAC, IP address or display name, for matching results.
It is a public label, not proof of device identity. Treat unauthenticated
responses as hints; verify the intended peer before trusting management results.
Review exposure of stable IDs and device names before enabling discovery.

## Revision of D37

**D40:** The STM32F103RET6 will not implement TLS or HTTPS. This is a
resource allocation decision, not a measured claim that TLS cannot fit.
D41–D42 replace D37's confidential channel requirement. Neither a gateway
nor a serial-only administration path is required for normal management.

## D41: management parity

HTTP over the W5500 and XMUP over USART must expose the same operations,
permissions and outcomes through one manager. Framing and error encoding
can differ. Neither transport is a read-only substitute for the other.

- Inspect identity, capabilities, status, diagnostics and the catalogue.
- Select, play, pause, resume, stop, navigate and adjust playback.
- Upload, preview, promote, install, replace, rename and delete shows.
- Configure the chain, boot selection and settings; save and restore them.
- Manage credentials after enrollment under separate credential-administration
  authority. Initial trust establishment and loss-of-access recovery remain
  controlled local procedures under D38, not anonymous commands.

Parity does not grant maintenance access, change legacy controls or remove
build, hardware, ownership or electrical safety checks.

## D42: message protection

Require application-layer authentication, integrity and replay protection
for management requests and responses, including upload chunks, operation
results and credential changes. Enforce these checks before accepting a
command or trusting a reply. Reject invalid or repeated messages across
sessions, restarts and transports. If verification is unavailable, deny
management rather than silently accepting unauthenticated commands.

**Traffic is observable.** A passive observer may see show images, names,
settings, actions and results. Authorization restricts what a caller can
request, not what an observer can read on the wire. Never transmit reusable
passwords, bearer credentials or secret keys in the clear, including during
rotation. Public discovery, custom headers, CRCs, device IDs and session
numbers are not authentication.

Select an established protocol and maintained implementation during the
communication design review. Demonstrate authenticated device identity,
safe credential lifecycle, bounded resource use and interoperability before
enabling management. No message format or algorithm is selected here.

## D38: controlled enrollment and revocable access

1. Start without a default password or network enrollment mode. Before
   enabling management, use a separately authorized local commissioning
   procedure with an independently verified device identity and trusted
   provisioning equipment. A serial connection alone must not open enrollment.
   Specify how the initial trust anchor is installed before relying on an
   authenticated management session; otherwise leave the device unenrolled.
2. Provision distinct credentials per controller and client, with an explicit
   role and revocation identifier. Keep the device's identity separate
   from client credentials. No fleet secret or UID-derived password. Bound
   the credential table and reject additions when full.
3. Require fresh authentication each session. For the standalone manager,
   evaluate manual entry of an individually issued credential after verifying
   the device. Keep it in memory only; never put it in a URL, browser storage,
   discovery request, log, diagnostic response or exported show.
4. Support authorized rotation and revocation through both transports
   after enrollment. Persist revocation before acknowledging it, invalidate affected
   sessions across both transports and reject stale grants after restart.
   A show settings reset must not restore revoked access. Corrupt or missing
   trust state disables protected operations, not safety enforcement.
5. For loss of all credentials require separately authorized local recovery,
   not an unauthenticated reset endpoint. Review secret storage, interrupted
   updates, backup restoration and rollback before enabling enrollment.
   Do not assume ordinary NOR records protect key material.

## D39: session and operation lifetime

Bound simultaneous sessions, authentication attempts, pending work, idle
time and absolute session lifetime. Use monotonic time for live deadlines;
invalidate sessions on reset. Avoid an unbounded retry queue or global lockout
that prevents safety handling. Confirm replay protection across reconnects.
Do not enable replayable early data for state changes.

- Authenticate and authorize before claiming staging, accepting upload data
  or starting a switch. Check the current grant and ownership on each chunk,
  finish, abort and private result query. An operation ID is not a credential.
- Bind work to its initiating principal and session. A second session, even
  on the other transport, cannot append or cancel it by knowing its ID.
  Keep public status separate from private operation details.
- Recheck authority before activation and before irreversible publication.
  On disconnect, expiry or revocation before that point, cancel pending
  activation, stop accepting data and release staging after safe cleanup.
  Finish any already-issued peripheral operation without publishing a new
  handle. Do not interrupt ordinary playback just because a client left.
- Once the journal commit has been issued, reconcile the durable outcome
  even if authority lapses. Never promise rollback or replay a create after
  a lost reply. In a new session, only the same principal who initiated the
  operation may inspect its retained result, and only with current permission.
  A different administrator cannot inspect it. An abandoned upload cannot resume.
  If the result has expired, refresh the catalogue and reconcile before retry.
  Treat install-and-play as two checks: a committed install can survive a
  denied activation. See [D32–D35](OWNERSHIP.md).

## Feasibility and verification gates

- **RET6:** the [W5500](../INTEGRATED_CONTROLLER_ARCHITECTURE.md) provides
  sockets, not TLS. Establish a suitable entropy source, device trust anchor,
  protected key storage and session freshness plan. Measure static
  buffers, stacks, peak authentication costs, Flash, watchdog progress and DMA refill
  latency under concurrent rendering. The 26,624 B remaining in the #199
  planning example must also cover VM, network and other services. It is
  not a security allocation. Require no heap and bounded cooperative work.
- **Browser:** test authenticated device identification across DHCP changes
  and whether the browser permits direct HTTP requests from the local file. A local file may send an opaque `null`
  origin. Do not grant that origin blanket access, reflect arbitrary origins
  or use ambient cookies. Preflight is not user authorization. Verify whether
  both target browsers can actually read discovery and authenticated replies
  under an acceptable CORS policy. If not, report R37 blocked rather than
  relaxing access controls. Offline desktop checks do not qualify networking.
- **Permission parity:** exercise both adapters with every role, absent,
  invalid and revoked credentials, a disabled writer, stale handles and
  legacy commands. Test altered requests and replies, cross-transport replay
  and replay after reset. Verify denial before a staging claim, unauthorized
  response, output change or storage mutation.
- **Lifecycle:** test disconnect, expiry, revocation and reset during staging,
  verification, commit and activation. Include lost responses, cross-client
  operation IDs, repeated requests, full session tables and interrupted
  credential updates. Check bounded service and recovery, not just error codes.

Keep these as acceptance cases until implementation. Transport profiles,
credential representation, trust bootstrap, session limits, browser policy
and exact wire errors still require review.
