# HP's Menu presence Worker

This is a cooperative presence registry for users running the same menu. It
does not discover DLLs or identify arbitrary players. Clients must explicitly
check in and query the Worker.

Deploy with:

```text
wrangler deploy
wrangler secret put PRESENCE_TOKEN
```

The client integration should keep the Worker URL and token out of gameplay
hooks, use a background worker, and treat network failures as optional. The
current DLL does not call this endpoint until a deployment URL is configured.
