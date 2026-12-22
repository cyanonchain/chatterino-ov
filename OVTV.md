# OVTV in Chatterino OV

Open a Twitch channel while logged in and use `/vanity` → **OVTV**.
Type part of a cosmetic name in a selector, then choose a match to preview it.
The 7TV selectors also accept searches by ID. Choose **None** to clear a slot.

**Sign in to OVTV** sends the current Twitch access token to
`https://api.ovtv.net/v1/session/token`. Only sign in if you trust that service
with your Twitch permissions. The OVTV session key stays in memory in the
editor. **Publish** replaces your public OVTV profile. **Reset OVTV** deletes
the entire profile, restoring the normal 7TV assignments. Neither action
changes your Twitch or 7TV account.

An OVTV profile fully replaces the native 7TV paint and badge, Chatterino
badge, global FFZ badge, and global Twitch vanity badges (bits, partner, and
similar), even when those OVTV slots are blank. Twitch roles, subscriptions,
channel badges (mod, VIP, broadcaster, and channel sub badges), and
channel-specific FFZ badges still come from Twitch/FFZ. Additional badge
replicas are cosmetic, not proof of a role. Aliases do not change the target
of profile links or moderation actions.

The client fetches public profiles at startup, every 30 seconds, and after
a confirmed write. Unchanged responses use the profile list's ETag and return
HTTP 304, so routine checks do not download the list again. When profiles
change, or a new user publishes cosmetics, messages already in chat update
their OVTV display names, paints, and badges.

## API operator

The supplied OVTV API 3.0 uses its own Twitch Client-ID for Helix requests
even when the access token was issued to a different desktop client. Apply
`tools/ovtv-api-desktop.patch` to the supplied API source **on the server** if
that fix is not already deployed. The patch uses the client ID returned by
Twitch validation, never an ID supplied by the desktop. From the API directory:

```sh
git apply --ignore-space-change --unidiff-zero /path/to/ovtv-api-desktop.patch
node test.mjs
```

Restart the API process after deployment. Keep the existing private config,
catalog and database. No secret or server configuration belongs in the client.

To update selector names after an API catalog change, run
`node tools/ovtv-catalog.mjs /path/to/ids.json` in the client repository
and rebuild. The generated catalog contains only allowed IDs and labels.
